// Spirit Tracks's text that names the player's controls (st_dialogue.hpp). Ported from LinkFarore's PH-PC-Recomp
// (runtime/src/dialogue.c, its Spirit Tracks part; commit 4797c2a).
#include "st_dialogue.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

#include "button_icons.hpp"
#include "clue_memory.hpp"
#include "ntr/recomp.h"

namespace st::dialogue {
namespace {

namespace bmg = ntr::bmg;

constexpr uint32_t kMesg = 0x4753454Du;  // "MESG"
constexpr uint32_t kBmg1 = 0x31676D62u;  // "bmg1"
constexpr uint32_t kInf1 = 0x31464E49u;  // "INF1"
constexpr uint32_t kDat1 = 0x31544144u;  // "DAT1"

// Port memory: a header (its magic, the bytes used), then rewritten messages, each after a prefix: its magic, the
// game's own offset of the message, the group, the message, the controls (scheme, gen).
constexpr uint32_t kPortMagic = 0x4C445453u;  // "STDL"
constexpr uint32_t kMsgMagic = 0x474D5453u;   // "STMG"
constexpr uint32_t kHeader = 32, kPrefix = 32;

bool in_ram(uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; }
bool in_port(uint32_t a) { return a >= NTR_PORT_MEM_BASE && a < NTR_PORT_MEM_BASE + NTR_PORT_MEM_SIZE; }

// The controls (main thread -> game thread).
std::mutex g_mutex;
bmg::Scheme g_scheme = bmg::kTouch;
std::map<std::string, std::string> g_names;
uint32_t g_gen = 0;
std::atomic<bool> g_on{false};
std::atomic<bool> g_reset{false};
std::atomic<bool> g_log{false};
std::atomic<uint32_t> g_last{~0u};  // the message looked up last: group << 16 | message

// The game thread's own: the rules, and the rewritten messages made (0: the rules changed nothing for those controls).
std::vector<bmg::Rule> g_rules;
bool g_parsed = false;
struct Made {
    int group = 0, msg = 0, scheme = 0;
    uint32_t orig = 0, gen = 0, addr = 0;
};
std::vector<Made> g_made;
int g_logged_group = -1, g_logged_msg = -1;

uint32_t alloc(NtrCpu* c, uint32_t n) {
    const uint32_t base = NTR_PORT_MEM_BASE;
    uint32_t used = ntr_rd32(c, base) == kPortMagic ? ntr_rd32(c, base + 4) : 0;
    if (used < kHeader || used > NTR_PORT_MEM_SIZE) used = kHeader;
    n = (n + 31) & ~31u;
    if (used + n > NTR_PORT_MEM_SIZE - NTR_PORT_MEM_KEEP) return 0;
    ntr_wr32(c, base, kPortMagic);
    ntr_wr32(c, base + 4, used + n);
    return base + used;
}

// DAT1's data in the file at `hdr` (0: not found), from its sections as the reference walks them.
uint32_t dat_of(NtrCpu* c, uint32_t hdr) {
    const uint32_t nsec = ntr_rd32(c, hdr + 0x0C);
    uint32_t o = 0x20;
    for (uint32_t i = 0; i < nsec && i < 8; i++) {
        const uint32_t tag = ntr_rd32(c, hdr + o), size = ntr_rd32(c, hdr + o + 4);
        if (tag == kDat1) return hdr + o + 8;
        if (size < 8 || size > 0x40000) return 0;
        o += size;
    }
    return 0;
}

// The message at `p` as units (a code whole: 0x1A, then its length in bytes in the next unit's low byte).
bmg::Units read_message(NtrCpu* c, uint32_t p) {
    bmg::Units u;
    for (int guard = 0; guard < 4000; guard++) {
        const uint16_t v = uint16_t(ntr_rd16(c, p));
        if (!v) break;
        if (v == 0x1A) {
            uint32_t len = ntr_rd8(c, p + 2);
            if (len < 4) len = 4;
            for (uint32_t j = 0; j < len; j += 2) u.push_back(uint16_t(ntr_rd16(c, p + j)));
            p += (len + 1) & ~1u;
            continue;
        }
        u.push_back(v);
        p += 2;
    }
    return u;
}

// --dev: each page's CRC, and the page as plain text (codes as {..}), for writing rules. Not kept anywhere but the log.
void log_pages(const std::string& file, int msg, const bmg::Units& u) {
    const std::vector<uint32_t> crcs = bmg::page_crcs(u);
    size_t i = 0;
    for (size_t pg = 0; pg < crcs.size(); pg++) {
        std::string text;
        for (int lines = 0; i < u.size(); i++) {
            const uint16_t v = u[i];
            if (v == '\n' && ++lines == 3) {
                i++;
                break;
            }
            if (v == 0x1A && i + 1 < u.size()) {
                text += "{..}";
                i += std::max<size_t>(2, (u[i + 1] & 0xFF) / 2) - 1;
                continue;
            }
            text += v == '\n' ? '/' : v >= 0x20 && v < 0x7F ? char(v) : '?';
        }
        std::fprintf(stderr, "text: %s %d page %zu crc %08x: %s\n", file.c_str(), msg, pg, unsigned(crcs[pg]),
                     text.c_str());
    }
}

void check_reset() {
    if (!g_reset.exchange(false)) return;
    g_made.clear();
    g_logged_group = g_logged_msg = -1;
}

void lookup(NtrCpu* c, uint32_t record, int msg) {
    const uint32_t inf = in_ram(record) ? ntr_rd32(c, record) : 0;
    if (!in_ram(inf) || ntr_rd32(c, inf) != kInf1) return;
    const uint32_t hdr = inf - 0x20;
    if (ntr_rd32(c, hdr) != kMesg || ntr_rd32(c, hdr + 4) != kBmg1) return;
    const uint32_t n = ntr_rd16(c, inf + 8), esz = ntr_rd16(c, inf + 10);
    const int group = int(ntr_rd16(c, inf + 0x0C));
    if (esz < 4 || n > 4000 || msg < 0 || uint32_t(msg) >= n) return;
    ntr::ClueText::shown(group, msg);
    g_last.store(uint32_t(group) << 16 | uint32_t(msg), std::memory_order_relaxed);
    const bool log = g_log.load(std::memory_order_relaxed);
    if (!log && !g_on.load(std::memory_order_relaxed)) {
        if (g_made.empty()) return;  // (off, and nothing was ever pointed at a copy)
    }
    const uint32_t dat = dat_of(c, hdr);
    if (!dat) return;
    const char* named = group_name(group);
    const std::string file = named ? named : "group" + std::to_string(group);
    const uint32_t entry = inf + 0x10 + uint32_t(msg) * esz;
    const uint32_t cur = ntr_rd32(c, entry);
    // The game's own offset: this one, or (pointed at a rewritten message) the one its prefix keeps.
    uint32_t orig = cur;
    const uint32_t at = dat + (cur & ~1u);
    if (in_port(at)) {
        const uint32_t pre = at - kPrefix;
        if (!in_port(pre) || ntr_rd32(c, pre) != kMsgMagic) return;  // (not ours: left alone)
        orig = ntr_rd32(c, pre + 4);
    }
    if (log && (group != g_logged_group || msg != g_logged_msg)) {
        g_logged_group = group, g_logged_msg = msg;
        log_pages(file, msg, read_message(c, dat + (orig & ~1u)));
    }
    // What the entry should point at now.
    bmg::Scheme scheme = bmg::kTouch;
    uint32_t gen = 0;
    std::map<std::string, std::string> names;
    if (g_on.load(std::memory_order_relaxed)) {
        std::lock_guard<std::mutex> lock(g_mutex);
        scheme = g_scheme, gen = g_gen, names = g_names;
    }
    uint32_t want = orig;
    bool named_rule = false;
    if (scheme != bmg::kTouch)
        for (const bmg::Rule& r : g_rules)
            if (r.msg == msg && r.file == file) named_rule = true;
    if (named_rule) {
        const Made* made = nullptr;
        for (const Made& m : g_made)
            if (m.group == group && m.msg == msg && m.orig == orig && m.scheme == scheme && m.gen == gen) made = &m;
        if (!made) {
            Made m;
            m.group = group, m.msg = msg, m.orig = orig, m.scheme = scheme, m.gen = gen;
            const bmg::Names fn = [&names](std::string_view t) {
                const auto it = names.find(std::string(t));
                return it == names.end() ? std::string() : it->second;
            };
            bmg::Units out;
            if (bmg::rewrite_message(g_rules, file, msg, read_message(c, dat + (orig & ~1u)), scheme, fn, out)) {
                const uint32_t bytes = uint32_t(out.size()) * 2 + 2;
                if (const uint32_t a = alloc(c, kPrefix + bytes)) {
                    const uint32_t prefix[] = {kMsgMagic, orig, uint32_t(group), uint32_t(msg), uint32_t(scheme), gen};
                    for (uint32_t k = 0; k < kPrefix / 4; k++) ntr_wr32(c, a + 4 * k, k < 6 ? prefix[k] : 0);
                    m.addr = a + kPrefix;
                    for (size_t k = 0; k < out.size(); k++) ntr_wr16(c, m.addr + 2 * uint32_t(k), out[k]);
                    ntr_wr16(c, m.addr + 2 * uint32_t(out.size()), 0);
                } else {
                    std::fprintf(stderr, "dialogue: port memory full, %s %d keeps the game's text\n", file.c_str(), msg);
                }
            }
            g_made.push_back(m);
            made = &g_made.back();
        }
        if (made->addr) want = (made->addr - dat) | (orig & 1u);
    }
    if (want != cur) ntr_wr32(c, entry, want);
}

}  // namespace

void set_enabled(bool on) { g_on.store(on); }

void set_controls(bmg::Scheme scheme, const std::map<std::string, std::string>& names) {
    uint32_t gen = bmg::crc32(0, &scheme, sizeof scheme);
    for (const auto& [k, v] : names) gen = bmg::crc32(bmg::crc32(gen, k.data(), k.size()), v.data(), v.size());
    if (gen == 0) gen = 1;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_scheme = scheme, g_names = names, g_gen = gen;
    for (auto& [k, v] : g_names) v = ntr::icons::spaced(v);  // (room for a button's icon: button_icons.hpp)
}

void reset() { g_reset.store(true), g_last.store(~0u); }

bool may_lose_a_file() {
    const uint32_t last = g_last.load(std::memory_order_relaxed);
    const char* name = last == ~0u ? nullptr : group_name(int(last >> 16));
    return name && loses_a_file(name, int(last & 0xFFFF));
}

void set_page_log(bool on) { g_log.store(on); }

}  // namespace st::dialogue

namespace sd = st::dialogue;

// Overlay 0 0x02067548 (USA) / 0x02067568 (Europe, both revisions): func_ov000_02067568(record, message), the INF1
// entry of a loaded message file's message; every message the game shows. The entry is pointed at the right text
// before the game reads it. Nothing while the setting is off, nothing was rewritten and --dev is off.
extern "C" void st_bmg_entry(NtrCpu* c) {
    sd::check_reset();
    if (!sd::g_parsed) sd::g_rules = ntr::bmg::parse_rules(sd::kRules), sd::g_parsed = true;
    if (sd::g_rules.empty() && !sd::g_log.load(std::memory_order_relaxed)) return;  // (no rules yet: nothing to do)
    sd::lookup(c, c->r[0], int(c->r[1] & 0xFFFFu));
}
