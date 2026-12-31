// In-game text that names the player's controls (bmg_text.hpp). Ported from LinkFarore's PH-PC-Recomp
// (runtime/src/dialogue.c, commit 4797c2a: rules_parse, crc_units, put_line, lines_of, rewrite, build).
#include "bmg_text.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ntr::bmg {

namespace {

std::string_view trim_cr(std::string_view s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

uint32_t rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint16_t rd16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
void wr32(uint8_t* p, uint32_t v) {
    p[0] = uint8_t(v), p[1] = uint8_t(v >> 8), p[2] = uint8_t(v >> 16), p[3] = uint8_t(v >> 24);
}

// The units in the code at i (1 for a character).
int code_len(const uint16_t* u, int i, int n) {
    if (u[i] != 0x1A || i + 1 >= n) return 1;
    const int bytes = u[i + 1] & 0xFF;
    int k = bytes / 2;
    if (k < 2) k = 2;
    return i + k <= n ? k : n - i;
}

void put_utf8(Units& s, std::string_view t) {
    for (size_t i = 0; i < t.size();) {
        uint32_t c = uint8_t(t[i++]);
        if (c >= 0xE0 && i + 2 <= t.size()) {
            c = ((c & 15) << 12) | ((uint8_t(t[i]) & 63) << 6) | (uint8_t(t[i + 1]) & 63);
            i += 2;
        } else if (c >= 0xC0 && c < 0xE0 && i < t.size()) {
            c = ((c & 31) << 6) | (uint8_t(t[i]) & 63);
            i += 1;
        }
        s.push_back(uint16_t(c));
    }
}

int hexv(int ch) { return std::isdigit(ch) ? ch - '0' : std::tolower(ch) - 'a' + 10; }

// A code from its hex (its length byte first): "08ff00000100".
void put_code_hex(Units& s, std::string_view h) {
    uint8_t b[64];
    int n = 0;
    b[n++] = 0x1A, b[n++] = 0;
    for (size_t i = 0; i + 1 < h.size() && n < 64; i += 2) b[n++] = uint8_t(hexv(h[i]) << 4 | hexv(h[i + 1]));
    if (n & 1) b[n++] = 0;
    for (int i = 0; i < n; i += 2) s.push_back(uint16_t(b[i] | b[i + 1] << 8));
}

bool all_lower_hex(std::string_view k) {
    if (k.empty()) return false;
    for (char ch : k)
        if (!std::isxdigit(uint8_t(ch)) || std::isupper(uint8_t(ch))) return false;
    return true;
}

// One replacement line to units.
void put_line(Units& s, std::string_view t, const Names& names) {
    while (!t.empty()) {
        if (t[0] == '{') {
            const size_t close = t.find('}');
            if (close != std::string_view::npos) {
                const std::string_view k = t.substr(1, close - 1);
                if (k.size() == 2 && k[0] == 'c' && k[1] >= '0' && k[1] <= '3') {
                    char h[13] = "08ff00000000";
                    h[9] = k[1];
                    put_code_hex(s, h);
                } else if (k == "NAME") {
                    put_code_hex(s, "06fe0000");
                } else if (all_lower_hex(k)) {
                    put_code_hex(s, k);
                } else {
                    const std::string nm = names ? names(k) : std::string();
                    put_utf8(s, nm.empty() ? t.substr(0, close + 1) : std::string_view(nm));
                }
                t.remove_prefix(close + 1);
                continue;
            }
        }
        size_t nx = 1;
        while (nx < t.size() && t[nx] != '{') nx++;
        put_utf8(s, t.substr(0, nx));
        t.remove_prefix(nx);
    }
}

// The message's lines: their starts (units); line i is [st[i], st[i+1] - 1) without its '\n'.
int lines_of(const uint16_t* u, int n, std::vector<int>& st) {
    st.clear();
    st.push_back(0);
    for (int i = 0; i < n;) {
        const int c = code_len(u, i, n);
        if (c == 1 && u[i] == '\n') {
            st.push_back(i + 1);
            i++;
            continue;
        }
        i += c;
    }
    const int k = int(st.size());
    st.push_back(n + 1);  // (the end of the last line + 1)
    return k;
}

}  // namespace

std::vector<Rule> parse_rules(std::string_view text) {
    std::vector<Rule> rules;
    Rule* cur = nullptr;
    std::string any, pad, phone;
    std::string* to = &any;
    const auto close = [&] {
        if (!cur) return;
        cur->any = std::string(trim_cr(any));
        cur->pad = std::string(trim_cr(pad));
        cur->phone = std::string(trim_cr(phone));
    };
    while (!text.empty()) {
        size_t e = text.find('\n');
        const std::string_view line = text.substr(0, e);
        text.remove_prefix(e == std::string_view::npos ? text.size() : e + 1);
        if (!line.empty() && line[0] == '#') continue;
        if (!line.empty() && line[0] == '@') {
            close();
            cur = nullptr;
            any.clear(), pad.clear(), phone.clear(), to = &any;
            Rule r;
            char file[32] = {}, pg[32] = {};
            unsigned crc = 0;
            int used = 0;
            const std::string head(trim_cr(line.substr(1)));
            if (std::sscanf(head.c_str(), "%31s %d %31s %x%n", file, &r.msg, pg, &crc, &used) != 4) continue;
            r.file = file, r.crc = crc;
            std::string_view fl = std::string_view(head).substr(size_t(used));
            while (!fl.empty() && (fl[0] == ' ' || fl[0] == '\t')) fl.remove_prefix(1);
            r.flags = std::string(fl);
            if (std::sscanf(pg, "%d-%d", &r.p0, &r.p1) != 2) r.p1 = r.p0 = std::atoi(pg);
            rules.push_back(std::move(r));
            cur = &rules.back();
            continue;
        }
        if (!cur) continue;
        if (trim_cr(line) == "--pad") {
            to = &pad;
            continue;
        }
        if (trim_cr(line) == "--phone") {
            to = &phone;
            continue;
        }
        to->append(line);
        to->push_back('\n');
    }
    close();
    return rules;
}

uint32_t crc32(uint32_t crc, const void* data, size_t n) {
    static uint32_t tab[256];
    static bool made = false;
    if (!made) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            tab[i] = c;
        }
        made = true;
    }
    const uint8_t* b = static_cast<const uint8_t*>(data);
    crc = ~crc;
    while (n--) crc = tab[(crc ^ *b++) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

uint32_t page_crc(const uint16_t* u, int a, int b) {
    static const char hx[] = "0123456789abcdef";
    uint32_t crc = 0;
    for (int i = a; i < b;) {
        const int k = code_len(u, i, b);
        if (k == 1 && u[i] != 0x1A) {
            const uint8_t le[2] = {uint8_t(u[i]), uint8_t(u[i] >> 8)};
            crc = crc32(crc, le, 2);
            i++;
            continue;
        }
        uint8_t buf[2 * 2 * 64 + 8];
        int m = 0;
        buf[m++] = '{', buf[m++] = 0;
        for (int j = 2; j < 2 * k && m < int(sizeof buf) - 4; j++) {
            const uint8_t byte = uint8_t(u[i + j / 2] >> (8 * (j & 1)));
            buf[m++] = uint8_t(hx[byte >> 4]), buf[m++] = 0;
            buf[m++] = uint8_t(hx[byte & 15]), buf[m++] = 0;
        }
        buf[m++] = '}', buf[m++] = 0;
        crc = crc32(crc, buf, size_t(m));
        i += k;
    }
    return crc;
}

std::vector<uint32_t> page_crcs(const Units& in) {
    const uint16_t* u = in.data();
    std::vector<int> st;
    const int nl = lines_of(u, int(in.size()), st);
    std::vector<uint32_t> out;
    for (int pg = 0; pg * 3 < nl; pg++) {
        const int lb = std::min((pg + 1) * 3, nl);
        out.push_back(page_crc(u, st[size_t(pg) * 3], st[size_t(lb)] - 1));
    }
    return out;
}

bool rewrite_message(const std::vector<Rule>& rules, std::string_view file, int msg, const Units& in, Scheme scheme,
                     const Names& names, Units& out) {
    out.clear();
    if (scheme == kTouch) return false;
    const uint16_t* u = in.data();
    const int n = int(in.size());
    std::vector<int> st;
    const int nl = lines_of(u, n, st);
    const int npages = (nl + 2) / 3;
    bool changed = false;
    int line = 0, emitted = 0;
    const auto sep = [&] {
        if (emitted++) out.push_back('\n');
    };
    for (int pg = 0; pg < npages;) {
        // (the rule whose text is there: two releases' rules can stand for one page)
        const Rule* r = nullptr;
        int lb = 0;
        for (const Rule& x : rules) {
            if (x.msg != msg || x.p0 != pg || x.file != file || x.p1 >= npages || x.p1 < x.p0) continue;
            lb = std::min((x.p1 + 1) * 3, nl);
            if (page_crc(u, st[size_t(pg) * 3], st[size_t(lb)] - 1) == x.crc) {
                r = &x;
                break;
            }
        }
        if (r) {
            std::string_view t = scheme == kPhone && !r->phone.empty()                    ? r->phone
                                 : (scheme == kPad || scheme == kPhone) && !r->pad.empty() ? r->pad
                                                                                           : r->any;
            int count = 0;
            while (true) {
                const size_t e = t.find('\n');
                std::string_view ln = t.substr(0, e);
                if (!ln.empty() && ln.back() == '\r') ln.remove_suffix(1);
                sep();
                put_line(out, ln, names);
                count++;
                if (e == std::string_view::npos) break;
                t.remove_prefix(e + 1);
            }
            if (r->p1 < npages - 1)
                while (count % 3) sep(), count++;  // (whole pages: the next page starts where the game expects)
            changed = true;
            pg = r->p1 + 1, line = lb;
            continue;
        }
        for (int k = 0; k < 3 && line < nl; k++, line++) {
            sep();
            for (int i = st[size_t(line)]; i < st[size_t(line) + 1] - 1; i++) out.push_back(u[i]);
        }
        pg++;
    }
    if (!changed) out.clear();
    return changed;
}

bool has_rules(const std::vector<Rule>& rules, std::string_view file) {
    for (const Rule& r : rules)
        if (r.file == file) return true;
    return false;
}

bool rewrite_file(const std::vector<Rule>& rules, std::string_view file, const uint8_t* f, uint32_t size,
                  Scheme scheme, const Names& names, Rebuilt& out) {
    out = {};
    if (scheme == kTouch || !has_rules(rules, file)) return false;
    if (size < 0x20 || std::memcmp(f, "MESGbmg1", 8) != 0 || f[0x10] != 2) return false;  // (UTF-16 files only)
    const uint32_t nsec = rd32(f + 0xC);
    uint32_t o = 0x20, inf = 0, dat = 0, dat_sz = 0;
    for (uint32_t i = 0; i < nsec && o + 8 <= size; i++) {
        const uint32_t sz = rd32(f + o + 4);
        if (!std::memcmp(f + o, "INF1", 4)) inf = o;
        if (!std::memcmp(f + o, "DAT1", 4)) dat = o, dat_sz = sz;
        if (sz < 8) break;
        o += sz;
    }
    if (!inf || !dat || inf + 0x10 > size || dat_sz < 8 || dat + dat_sz > size) return false;
    const uint32_t nmsg = rd16(f + inf + 8), esz = rd16(f + inf + 10);
    if (esz < 4 || inf + 0x10 + nmsg * esz > size) return false;
    std::vector<uint8_t> nd;
    nd.reserve(dat_sz * 2 + 4096);
    std::vector<uint32_t> newoff(nmsg);
    bool any = false;
    uint32_t first = nmsg ? rd32(f + inf + 0x10) & ~1u : 0;
    if (first > dat_sz - 8) first = 0;
    nd.insert(nd.end(), f + dat + 8, f + dat + 8 + first);
    Units msg, rewritten;
    for (uint32_t m = 0; m < nmsg; m++) {
        const uint32_t raw = rd32(f + inf + 0x10 + m * esz), off = raw & ~1u;
        const uint32_t next = m + 1 < nmsg ? rd32(f + inf + 0x10 + (m + 1) * esz) & ~1u : dat_sz - 8;
        if (off > dat_sz - 8 || next > dat_sz - 8 || next < off) return false;
        msg.clear();
        uint32_t p = dat + 8 + off;
        while (p + 1 < dat + 8 + next) {
            const uint16_t v = rd16(f + p);
            if (!v) break;
            if (v == 0x1A && p + 2 < size) {  // a code: copied whole (it may hold zeros)
                const uint32_t len = f[p + 2] < 4 ? 4 : f[p + 2];
                for (uint32_t j = 0; j < len && p + j + 1 < size; j += 2) msg.push_back(rd16(f + p + j));
                p += (len + 1) & ~1u;
                continue;
            }
            msg.push_back(v);
            p += 2;
        }
        const bool changed = rewrite_message(rules, file, int(m), msg, scheme, names, rewritten);
        newoff[m] = uint32_t(nd.size()) | (raw & 1u);
        if (changed) {
            for (uint16_t v : rewritten) nd.push_back(uint8_t(v)), nd.push_back(uint8_t(v >> 8));
            nd.push_back(0), nd.push_back(0);
            any = true;
        } else {
            nd.insert(nd.end(), f + dat + 8 + off, f + dat + 8 + next);
        }
    }
    if (!any) return false;
    const uint32_t dat_end = dat + dat_sz, ndat_sz = (8 + uint32_t(nd.size()) + 31) & ~31u;
    const int32_t delta = int32_t(ndat_sz) - int32_t(dat_sz);
    std::vector<uint8_t>& d = out.bytes;
    d.assign(size_t(int64_t(size) + delta), 0);
    std::memcpy(d.data(), f, dat + 8);
    std::memcpy(d.data() + dat + 8, nd.data(), nd.size());
    std::memcpy(d.data() + dat + ndat_sz, f + dat_end, size - dat_end);
    wr32(d.data() + 8, uint32_t(int32_t(rd32(f + 8)) + delta));  // (the size field as the game had it, moved likewise)
    wr32(d.data() + dat + 4, ndat_sz);
    for (uint32_t m = 0; m < nmsg; m++) wr32(d.data() + inf + 0x10 + m * esz, newoff[m]);
    out.dat_end = dat_end;
    out.delta = delta;
    return true;
}

uint32_t file_size(const std::function<uint32_t(uint32_t offset)>& read32) {
    if (read32(0) != 0x4753454Du || read32(4) != 0x31676D62u) return 0;  // "MESG" "bmg1"
    const uint32_t nsec = read32(0xC);
    uint32_t size = 0x20;
    for (uint32_t i = 0; i < nsec && i < 16; i++) {
        const uint32_t sz = read32(size + 4);
        if (sz < 8 || sz > 0x100000) return 0;
        size += sz;
    }
    return size > 0x100000 ? 0 : size;
}

}  // namespace ntr::bmg
