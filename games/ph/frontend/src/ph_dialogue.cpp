// Phantom Hourglass's text that names the player's controls (ph_dialogue.hpp). Ported from LinkFarore's PH-PC-Recomp
// (runtime/src/dialogue.c, commit 4797c2a).
#include "ph_dialogue.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

#include "button_icons.hpp"
#include "clue_memory.hpp"
#include "ntr/recomp.h"

namespace ph::dialogue {
namespace {

namespace bmg = ntr::bmg;

// The game's message files by BMGFileIndex (the index BMGGroups::Load takes), as PH-PC-Recomp names them.
const char* const kFiles[] = {
    "system", "regular", "battle", "test", "default", "sea", "kaitei", "main_isl", "brave", "flame", "wind",
    "frost", "power", "wisdom", "ghost", "hidari", "sennin", "ship", "collect", "mainselect", "field",
    "wisdom_dngn", "demo", "battleCommon", "bossLast1", "bossLast3", "torii", "myou", "kojima1", "kojima2",
    "kojima5", "kojima3", "staff", "kaitei_F"};
constexpr int kFileCount = int(sizeof kFiles / sizeof kFiles[0]);

// BMGGroups: +0 its records (0x1C bytes each), +4 how many. BMGFileInfo: +0..+0x10 the file and its sections.
constexpr uint32_t kRecordSize = 0x1C;
constexpr int kRecordFields = 5;
constexpr uint32_t kNone = 0xFFFFFFFFu;

// Port memory: a header (its magic, the bytes used), then copies, each after a prefix that says what it is (so a
// record pointed at one is understood again after a save state is loaded).
constexpr uint32_t kPortMagic = 0x4C445450u;  // "PTDL"
constexpr uint32_t kCopyMagic = 0x43474D42u;  // "BMGC"
constexpr uint32_t kHeader = 32, kPrefix = 64;

bool in_ram(uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; }
bool in_port(uint32_t a) { return a >= NTR_PORT_MEM_BASE && a < NTR_PORT_MEM_BASE + NTR_PORT_MEM_SIZE; }

// The controls (main thread -> game thread).
std::mutex g_mutex;
bmg::Scheme g_scheme = bmg::kTouch;
std::map<std::string, std::string> g_names;
uint32_t g_gen = 0;
std::atomic<bool> g_on{false};
std::atomic<bool> g_reset{false};

// The game thread's own.
std::vector<bmg::Rule> g_rules;
bool g_parsed = false;
struct Pending {
    uint32_t self = 0;
    int idx = 0, age = 0;
    uint32_t count = 0;
    uint32_t before[64] = {};
};
std::vector<Pending> g_pending;
struct Loaded {
    uint32_t entry = 0;
    int idx = 0;
    uint32_t orig_hdr = 0;
    uint32_t off[kRecordFields] = {};
    uint32_t src_crc = 0;
    int scheme = bmg::kTouch;
    uint32_t gen = 0;
    uint32_t copy = 0;  // the copy the record points at (0: the game's own)
};
std::vector<Loaded> g_loaded;
struct Copy {
    uint32_t src_crc = 0;
    int scheme = 0;
    uint32_t gen = 0;
    uint32_t base = 0, dat_end = 0;  // base 0: nothing to change in that file for that scheme
    int32_t delta = 0;
};
std::vector<Copy> g_copies;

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

void point_at(NtrCpu* c, Loaded& l, const Copy& cp) {
    for (int k = 0; k < kRecordFields; k++) {
        if (l.off[k] == kNone) continue;
        const uint32_t o = l.off[k];
        ntr_wr32(c, l.entry + 4u * uint32_t(k), cp.base + (o < cp.dat_end ? o : uint32_t(int32_t(o) + cp.delta)));
    }
    l.copy = cp.base;
}

void point_back(NtrCpu* c, Loaded& l) {
    for (int k = 0; k < kRecordFields; k++)
        if (l.off[k] != kNone) ntr_wr32(c, l.entry + 4u * uint32_t(k), l.orig_hdr + l.off[k]);
    l.copy = 0;
}

// The copy of l's file for `scheme`: from the ones made, or made now (nullptr: the file cannot be read).
const Copy* copy_for(NtrCpu* c, Loaded& l, bmg::Scheme scheme, uint32_t gen, const bmg::Names& names) {
    const uint32_t hdr = l.orig_hdr;
    const uint32_t size = bmg::file_size([&](uint32_t o) { return ntr_rd32(c, hdr + o); });
    if (!size) return nullptr;
    std::vector<uint8_t> f(size);
    for (uint32_t i = 0; i < size; i += 4) {
        const uint32_t v = ntr_rd32(c, hdr + i);
        for (uint32_t b = 0; b < 4 && i + b < size; b++) f[i + b] = uint8_t(v >> (8 * b));
    }
    l.src_crc = bmg::crc32(0, f.data(), f.size()) ^ uint32_t(l.idx);
    for (const Copy& cp : g_copies)
        if (cp.src_crc == l.src_crc && cp.scheme == scheme && cp.gen == gen) return &cp;
    Copy cp;
    cp.src_crc = l.src_crc, cp.scheme = scheme, cp.gen = gen;
    bmg::Rebuilt out;
    if (bmg::rewrite_file(g_rules, kFiles[l.idx], f.data(), size, scheme, names, out)) {
        const uint32_t n = uint32_t(out.bytes.size());
        if (const uint32_t at = alloc(c, kPrefix + n)) {
            const uint32_t prefix[] = {kCopyMagic, uint32_t(l.idx), l.orig_hdr, uint32_t(scheme), gen,
                                       l.off[0], l.off[1], l.off[2], l.off[3], l.off[4], n};
            for (uint32_t i = 0; i < kPrefix / 4; i++) ntr_wr32(c, at + 4 * i, i < 11 ? prefix[i] : 0);
            out.bytes.resize((n + 3) & ~3u, 0);
            for (uint32_t i = 0; i < out.bytes.size(); i += 4) {
                uint32_t v;
                std::memcpy(&v, &out.bytes[i], 4);
                ntr_wr32(c, at + kPrefix + i, v);
            }
            cp.base = at + kPrefix, cp.dat_end = out.dat_end, cp.delta = out.delta;
        } else {
            std::fprintf(stderr, "dialogue: port memory full, %s keeps the game's text\n", kFiles[l.idx]);
        }
    }
    g_copies.push_back(cp);
    return &g_copies.back();
}

// The record pointed at the copy for the controls in use (or back at the game's own text).
void sync(NtrCpu* c, size_t i) {
    Loaded& l = g_loaded[i];
    const uint32_t hdr = ntr_rd32(c, l.entry);
    const bool ours = l.copy && hdr == l.copy;
    if (!ours && hdr != l.orig_hdr) {  // (unloaded, or another file there now)
        g_loaded.erase(g_loaded.begin() + std::ptrdiff_t(i));
        return;
    }
    bmg::Scheme scheme = bmg::kTouch;
    uint32_t gen = 0;
    std::map<std::string, std::string> names;
    if (g_on.load(std::memory_order_relaxed)) {
        std::lock_guard<std::mutex> lock(g_mutex);
        scheme = g_scheme, gen = g_gen, names = g_names;
    }
    if (l.scheme == scheme && l.gen == gen) return;
    l.scheme = scheme, l.gen = gen;
    const Copy* cp = nullptr;
    if (scheme != bmg::kTouch) {
        const bmg::Names fn = [&names](std::string_view t) {
            const auto it = names.find(std::string(t));
            return it == names.end() ? std::string() : it->second;
        };
        cp = copy_for(c, l, scheme, gen, fn);  // (nullptr: the file cannot be read; not tried again for these controls)
    }
    if (cp && cp->base) point_at(c, l, *cp);
    else if (ours) point_back(c, l);
}

// A load noted by ph_bmg_load: which record took the new file.
void take_pending(NtrCpu* c) {
    for (size_t p = 0; p < g_pending.size();) {
        Pending& pe = g_pending[p];
        const uint32_t ents = ntr_rd32(c, pe.self);
        bool found = false;
        for (uint32_t i = 0; i < pe.count && in_ram(ents); i++) {
            const uint32_t e = ents + i * kRecordSize, hdr = ntr_rd32(c, e);
            if (!hdr || hdr == pe.before[i] || !in_ram(hdr)) continue;
            for (size_t k = 0; k < g_loaded.size(); k++)
                if (g_loaded[k].entry == e) {
                    g_loaded.erase(g_loaded.begin() + std::ptrdiff_t(k));
                    break;
                }
            Loaded l;
            l.entry = e, l.idx = pe.idx, l.orig_hdr = hdr;
            for (int k = 0; k < kRecordFields; k++) {
                const uint32_t v = ntr_rd32(c, e + 4u * uint32_t(k));
                l.off[k] = v ? v - hdr : kNone;
            }
            g_loaded.push_back(l);
            sync(c, g_loaded.size() - 1);
            found = true;
            break;
        }
        if (found || ++pe.age > 600) g_pending.erase(g_pending.begin() + std::ptrdiff_t(p));
        else p++;
    }
}

// A record pointed at one of our copies that we know nothing of (a save state loaded): known again by the copy's prefix.
bool recover(NtrCpu* c, uint32_t entry, uint32_t hdr) {
    const uint32_t pre = hdr - kPrefix;
    if (!in_port(pre) || ntr_rd32(c, pre) != kCopyMagic) return false;
    Loaded l;
    l.entry = entry;
    l.idx = int(ntr_rd32(c, pre + 4));
    l.orig_hdr = ntr_rd32(c, pre + 8);
    l.scheme = int(ntr_rd32(c, pre + 12));
    l.gen = ntr_rd32(c, pre + 16);
    for (int k = 0; k < kRecordFields; k++) l.off[k] = ntr_rd32(c, pre + 20 + 4u * uint32_t(k));
    if (l.idx < 0 || l.idx >= kFileCount || !in_ram(l.orig_hdr) || ntr_rd32(c, l.orig_hdr) != 0x4753454Du) return false;
    l.copy = hdr;
    g_loaded.push_back(l);
    return true;
}

void check_reset() {
    if (!g_reset.exchange(false)) return;
    g_pending.clear();
    g_loaded.clear();
    g_copies.clear();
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

void reset() { g_reset.store(true); }

}  // namespace ph::dialogue

namespace pd = ph::dialogue;

// Main 0x020372AC (USA) / 0x020372F0 (Europe), Thumb: BMGGroups::Load(this, BMGFileIndex, heap). Notes the records
// as they are; the one that changes took the file (take_pending, at the next lookup).
extern "C" void ph_bmg_load(NtrCpu* c) {
    pd::check_reset();
    const uint32_t self = c->r[0];
    const int idx = int(int32_t(c->r[1]));
    if (!pd::in_ram(self) || idx < 0 || idx >= pd::kFileCount) return;
    pd::Pending p;
    p.self = self, p.idx = idx;
    const uint32_t ents = ntr_rd32(c, self);
    p.count = std::min<uint32_t>(ntr_rd32(c, self + 4), 64);
    if (!pd::in_ram(ents)) p.count = 0;
    for (uint32_t i = 0; i < p.count; i++) p.before[i] = ntr_rd32(c, ents + i * pd::kRecordSize);
    if (pd::g_pending.size() >= 8) pd::g_pending.erase(pd::g_pending.begin());
    pd::g_pending.push_back(p);
}

// Main 0x02037214 (USA) / 0x02037258 (Europe): BMGFileInfo::GetEntryINF1(this, message), every message the game shows.
// The record is pointed at the right copy before the game reads it.
extern "C" void ph_bmg_entry(NtrCpu* c) {
    pd::check_reset();
    if (!pd::g_parsed) pd::g_rules = ntr::bmg::parse_rules(pd::kRules), pd::g_parsed = true;
    if (!pd::g_pending.empty()) pd::take_pending(c);
    const uint32_t entry = c->r[0];
    if (const uint32_t inf = pd::in_ram(entry) ? ntr_rd32(c, entry + 4) : 0; pd::in_ram(inf) || pd::in_port(inf))
        ntr::ClueText::shown(int(ntr_rd16(c, inf + 0x0C)), int(c->r[1] & 0xFFFFu));
    for (size_t i = 0; i < pd::g_loaded.size(); i++)
        if (pd::g_loaded[i].entry == entry) return pd::sync(c, i);
    const uint32_t hdr = ntr_rd32(c, entry);
    if (pd::in_port(hdr) && pd::recover(c, entry, hdr)) pd::sync(c, pd::g_loaded.size() - 1);
}
