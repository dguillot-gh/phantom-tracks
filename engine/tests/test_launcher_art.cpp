// The launcher's pictures from the player's ROM (frontend/src/launcher_art.hpp): reading them, the kept files and their
// names, whose turn it is, what happens without them, and the enlarging against waifu2x's own numbers. Everything here
// is made up: no game's file or picture is in this test.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "launcher_art.hpp"
#include "launcher_plain.hpp"
#include "png.hpp"

namespace fs = std::filesystem;
namespace la = ntr::launcher_art;
using Bytes = std::vector<uint8_t>;

#define CHECK(x) \
    do { \
        if (!(x)) std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x), std::exit(1); \
    } while (0)

static void u16(Bytes& b, uint32_t v) { b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8)); }
static void u32(Bytes& b, uint32_t v) { u16(b, v), u16(b, v >> 16); }
static void set32(Bytes& b, size_t at, uint32_t v) { for (int i = 0; i < 4; i++) b[at + size_t(i)] = uint8_t(v >> (8 * i)); }
static void text(Bytes& b, const std::string& s) { b.insert(b.end(), s.begin(), s.end()); }

static Bytes narc(const std::vector<Bytes>& files) {
    Bytes table, data, out;
    for (const Bytes& f : files) {
        u32(table, uint32_t(data.size()));
        data.insert(data.end(), f.begin(), f.end());
        u32(table, uint32_t(data.size()));
    }
    text(out, "NARC"), u32(out, 0x0100FFFE), u32(out, 0), u16(out, 16), u16(out, 3);
    text(out, "BTAF"), u32(out, uint32_t(12 + table.size())), u16(out, uint32_t(files.size())), u16(out, 0);
    out.insert(out.end(), table.begin(), table.end());
    text(out, "BTNF"), u32(out, 16), u32(out, 4), u16(out, 0), u16(out, 1);
    text(out, "GMIF"), u32(out, uint32_t(8 + data.size()));
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

struct Dir {
    std::map<std::string, Dir> dirs;
    std::map<std::string, Bytes> files;
};
static Bytes rom(const std::map<std::string, Bytes>& files) {
    Dir root;
    for (const auto& [path, data] : files) {
        Dir* d = &root;
        size_t from = 0;
        for (size_t slash; (slash = path.find('/', from)) != std::string::npos; from = slash + 1) d = &d->dirs[path.substr(from, slash - from)];
        d->files[path.substr(from)] = data;
    }
    std::vector<const Dir*> order{&root};  // (numbered as they are found)
    std::map<const Dir*, uint32_t> number{{&root, 0}};
    for (size_t i = 0; i < order.size(); i++)
        for (const auto& [name, d] : order[i]->dirs) number[&d] = uint32_t(order.size()), order.push_back(&d);
    Bytes heads, names, table, data;
    uint32_t id = 0;
    for (const Dir* d : order) {
        u32(heads, uint32_t(order.size() * 8 + names.size())), u16(heads, id), u16(heads, 0xF000);
        for (const auto& [name, f] : d->files) {
            names.push_back(uint8_t(name.size())), text(names, name);
            u32(table, uint32_t(data.size())), data.insert(data.end(), f.begin(), f.end()), u32(table, uint32_t(data.size()));
            id++;
        }
        for (const auto& [name, sub] : d->dirs) names.push_back(uint8_t(0x80 | name.size())), text(names, name), u16(names, 0xF000 | number[&sub]);
        names.push_back(0);
    }
    Bytes out(0x200, 0);
    set32(out, 0x40, uint32_t(out.size())), set32(out, 0x44, uint32_t(heads.size() + names.size()));
    out.insert(out.end(), heads.begin(), heads.end()), out.insert(out.end(), names.begin(), names.end());
    while (out.size() % 4) out.push_back(0xFF);
    set32(out, 0x48, uint32_t(out.size())), set32(out, 0x4C, uint32_t(table.size()));
    const uint32_t start = uint32_t(out.size() + table.size());
    for (size_t i = 0; i < table.size(); i += 4) set32(table, i, start + uint32_t(table[i] | table[i + 1] << 8 | table[i + 2] << 16 | uint32_t(table[i + 3]) << 24));
    out.insert(out.end(), table.begin(), table.end()), out.insert(out.end(), data.begin(), data.end());
    return out;
}
static void write(const fs::path& p, const Bytes& b) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
    CHECK(f.good());
}
static Bytes colours() {  // 0 blue, 1 red, 2 green, 3 white
    Bytes b;
    for (uint32_t c : {31u << 10, 31u, 31u << 5, 0x7FFFu}) u16(b, c);
    return b;
}
static std::map<std::string, Bytes> spirit_files() {
    Bytes painting(256 * 192), logo(256 * 128, 0);
    for (size_t i = 0; i < painting.size(); i++) painting[i] = uint8_t((i % 256 / 40 + i / 256 / 30) % 4);
    for (size_t y = 20; y < 100; y++) for (size_t x = 30; x < 220; x++) logo[y * 256 + x] = x < 120 ? 1 : 3;
    std::map<std::string, Bytes> out = {{"Event/other.bin", {1, 2, 3}}, {"zz.bin", {4}},
                                        {"English/Screen/tex2d.bin", narc({{1}, {2}, {3}, colours(), logo})}};
    for (const char* k : {"ED_02", "ED_03", "ED_04", "ED_05", "ED_11"}) {
        out[std::string("Event/Kamishibai/ed/") + k + ".ntft"] = painting;
        out[std::string("Event/Kamishibai/ed/") + k + ".ntfp"] = colours();
    }
    return out;
}
static std::map<std::string, Bytes> hourglass_files() {
    std::map<std::string, Bytes> f = spirit_files(), out;
    for (const char* k : {"kami1/kami1-01", "kami1/kami1-06", "kami3/kami3-07"}) {
        out[std::string("Event/Kamishibai/") + k + ".ntft"] = f["Event/Kamishibai/ed/ED_02.ntft"];
        out[std::string("Event/Kamishibai/") + k + ".ntfp"] = colours();
    }
    out["English/Menu/Tex2D/title.bin"] = narc({colours(), Bytes(256 * 128, 2)});
    return out;
}
static size_t kept(const fs::path& game) {
    size_t n = 0;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(game / la::kFolder, ec)) n += e.is_regular_file();
    return n;
}

static void test_read(const fs::path& dir) {
    const fs::path p = dir / "a.nds";
    write(p, rom(spirit_files()));
    la::Art art;
    CHECK(la::read(p, "st", 0, art));
    CHECK(art.painting.w == 256 && art.painting.h == 192 && art.logo.w == 256 && art.logo.h == 128);
    CHECK(art.painting.argb[0] == 0xFF0000FFu && art.painting.argb[45] == 0xFFFF0000u && art.painting.argb[90] == 0xFF00FF00u);
    CHECK(art.logo.argb[0] == 0 && art.logo.argb[50 * 256 + 60] == 0xFFFF0000u && art.logo.argb[50 * 256 + 200] == 0xFFFFFFFFu);
    CHECK(la::read(p, "st", 4, art) && !la::read(p, "st", 5, art) && !la::read(p, "ph", 0, art) && !la::read(p, "xx", 0, art) && !la::read(dir / "none.nds", "st", 0, art));
    for (const char* gone : {"Event/Kamishibai/ed/ED_02.ntft", "Event/Kamishibai/ed/ED_02.ntfp", "English/Screen/tex2d.bin"}) {
        auto f = spirit_files();
        f.erase(gone);
        write(p, rom(f));
        CHECK(!la::read(p, "st", 0, art));
    }
    auto shorter = spirit_files();
    shorter["Event/Kamishibai/ed/ED_02.ntft"].resize(1000);
    write(p, rom(shorter));
    CHECK(!la::read(p, "st", 0, art));
    // Damaged files: nothing, and no crash.
    const Bytes whole = rom(spirit_files());
    for (size_t n : {size_t(0), size_t(100), size_t(0x200), size_t(0x260), size_t(0x300), whole.size() / 8}) {
        write(p, Bytes(whole.begin(), whole.begin() + std::ptrdiff_t(n)));
        CHECK(!la::read(p, "st", 0, art));
    }
    uint32_t seed = 1;
    for (int k = 0; k < 200; k++) {
        Bytes bad = whole;
        for (int i = 0; i < 20; i++) {
            seed = seed * 1664525u + 1013904223u;
            bad[seed % 0x500] = uint8_t(seed >> 24);
        }
        write(p, bad);
        la::read(p, "st", 0, art);
    }
}

static void test_turns() {
    CHECK(la::paintings("ph").size() == 3 && la::paintings("st").size() == 5 && la::paintings("").empty());
    CHECK(la::next_turn("ph", -1) == 0 && la::next_turn("ph", 0) == 1 && la::next_turn("ph", 1) == 2 && la::next_turn("ph", 2) == 0);
    CHECK(la::next_turn("st", -1) == 0 && la::next_turn("st", 0) == 1 && la::next_turn("st", 4) == 0 && la::next_turn("ph", 99) < 3 && la::next_turn("zz", 4) == 0);
}

static void test_key(const fs::path& dir) {
    const fs::path a = dir / "k.nds", b = dir / "k2.nds";
    write(a, {1, 2, 3}), write(b, {1, 2, 3});
    const auto t = fs::last_write_time(a);
    fs::last_write_time(b, t);
    const std::string k = la::cache_key(a);
    CHECK(k.size() == 16 && k == la::cache_key(a) && k != la::cache_key(b));
    fs::last_write_time(a, t + std::chrono::seconds(5));
    CHECK(k != la::cache_key(a));
    fs::last_write_time(a, t);
    CHECK(k == la::cache_key(a));
    write(a, {1, 2, 3, 4}), fs::last_write_time(a, t);
    CHECK(k != la::cache_key(a));
    CHECK(la::cache_key({}).empty() && la::cache_key(dir / "none").empty() && la::cache_key(dir).empty());
}

static void test_png() {
    const std::vector<uint32_t> px = {0x00000000u, 0x80FF0102u, 0xFF030405u, 0x01FFFFFFu, 0xFFFFFFFFu, 0x7F102030u};
    std::vector<uint32_t> back;
    int w = 0, h = 0;
    CHECK(ntr::decode_png(ntr::encode_png(px.data(), 3, 2, true), back, w, h) && w == 3 && h == 2 && back == px);
    CHECK(ntr::decode_png(ntr::encode_png(px.data(), 3, 2), back, w, h) && back[1] == 0xFFFF0102u);
    Bytes broken = ntr::encode_png(px.data(), 3, 2, true);
    broken.resize(broken.size() / 2);
    CHECK(!ntr::decode_png(broken, back, w, h));
}

// The numbers of engine/tools/make_waifu2x_weights.py, which runs the network as waifu2x has it (whole, in full floats).
static void test_upscale() {
    ntr::RomPicture in, one, four;
    in.w = 75, in.h = 41;
    for (int y = 0; y < in.h; y++)
        for (int x = 0; x < in.w; x++) {
            const int r = (x * 7 + y * 3) % 256, g = (x - 30) * (x - 30) + (y - 20) * (y - 20) < 150 ? 220 : 40;
            const int b = (x / 6 + y / 5) % 2 == 0 ? 200 : 90;
            in.argb.push_back((x < 10 ? 0u : 0xFF000000u) | uint32_t(r << 16 | g << 8 | b));
        }
    CHECK(la::upscale(in, one, {}));
    CHECK(one.w == 150 && one.h == 82);
    static constexpr struct { int x, y, c[3]; } kReference[] = {
        {0, 0, {0, 40, 199}},     {149, 81, {126, 42, 197}}, {60, 40, {15, 218, 108}}, {127, 50, {4, 36, 109}},
        {128, 50, {9, 40, 95}},   {37, 11, {144, 42, 206}},  {83, 63, {125, 42, 199}}, {100, 5, {99, 40, 199}},
        {14, 80, {167, 41, 93}},  {149, 0, {8, 39, 201}},
    };
    for (const auto& r : kReference) {
        const uint32_t p = one.argb[size_t(r.y * one.w + r.x)];
        for (int c = 0; c < 3; c++) {
            const int is = int(p >> (16 - 8 * c) & 255);
            if (std::abs(is - r.c[c]) > 2) std::fprintf(stderr, "(%d, %d) colour %d: %d, not %d\n", r.x, r.y, c, is, r.c[c]), std::exit(1);
        }
        CHECK((p >> 24) == (r.x / 2 < 10 ? 0u : 255u));
    }
    la::Work work;
    std::atomic<int> started{0};
    work.threads = 4, work.on_thread = [&] { started++; };
    CHECK(la::upscale(in, four, work) && four.argb == one.argb && started == 3);
    work.cancelled = [] { return true; };
    CHECK(!la::upscale(in, four, work));
}

static void test_make(const fs::path& dir) {
    const fs::path game = dir / "st", p = dir / "st.nds";
    write(p, rom(spirit_files()));
    la::Work work;
    work.threads = int(std::max(1u, std::min(4u, std::thread::hardware_concurrency())));
    std::vector<std::pair<la::Art, bool>> seen;
    auto see = [&](const la::Art& a, bool fine) { seen.emplace_back(a, fine); };
    CHECK(la::make("st", p, game, 0, 1, work, see));
    CHECK(seen.size() == 2 && !seen[0].second && seen[1].second);  // the plain one at once, then the enlarged one
    CHECK(seen[0].first.painting.w == 256 && seen[1].first.painting.w == 1024 && seen[1].first.painting.h == 768);
    CHECK(seen[0].first.logo.w == seen[1].first.logo.w && seen[0].first.logo.h == seen[1].first.logo.h);
    const auto& logo = seen[1].first.logo;
    CHECK(logo.w == (190 + 12) * 2 && logo.h == (80 + 12) * 2 && (logo.argb[0] >> 24) < 20);
    CHECK((logo.argb[size_t(logo.h / 2 * logo.w + 60)] >> 24) == 255 && (logo.argb[size_t(logo.h / 2 * logo.w + 60)] >> 16 & 255) > 240);
    const std::string key = la::cache_key(p);
    CHECK(kept(game) == 2 && fs::exists(la::cache_file(game, key, "logo")) && fs::exists(la::cache_file(game, key, "ED_02")));
    // The next opening: only what was kept, the same pictures.
    const auto made = seen[1].first;
    seen.clear();
    CHECK(la::make("st", p, game, 0, 1, work, see));
    CHECK(seen.size() == 1 && seen[0].second && seen[0].first.painting.argb == made.painting.argb && seen[0].first.logo.argb == made.logo.argb);
    CHECK(la::make("st", p, game, 0, 1, work, {}));  // (nobody looking: nothing to do)
    // A damaged kept file is made again; here it is given up straight after the plain one.
    write(la::cache_file(game, key, "ED_02"), {1, 2, 3});
    bool stop = false;
    work.cancelled = [&] { return stop; };
    seen.clear();
    auto see_once = [&](const la::Art& a, bool fine) { see(a, fine), stop = true; };
    CHECK(!la::make("st", p, game, 0, 1, work, see_once));
    CHECK(seen.size() == 1 && !seen[0].second);
    // Another ROM: the old files go.
    fs::last_write_time(p, fs::last_write_time(p) + std::chrono::seconds(9));
    write(game / la::kFolder / "half.png.tmp", {1});
    stop = false, seen.clear();
    CHECK(!la::make("st", p, game, 0, 1, work, see_once));
    CHECK(seen.size() == 1 && !seen[0].second && kept(game) == 0);
    // In their turn: the one on show first, the others after it; what is kept is not made again.
    stop = false, seen.clear();
    CHECK(la::make("st", p, game, 4, 2, work, see));  // (the last one, then the first)
    const std::string again = la::cache_key(p);
    CHECK(seen.size() == 2 && kept(game) == 3 && fs::exists(la::cache_file(game, again, "ED_03")) && fs::exists(la::cache_file(game, again, "ED_02")));
    const auto was = fs::last_write_time(la::cache_file(game, again, "ED_02")) - std::chrono::hours(1);
    fs::last_write_time(la::cache_file(game, again, "ED_02"), was);
    CHECK(la::make("st", p, game, 4, 2, work, {}) && kept(game) == 3 && fs::last_write_time(la::cache_file(game, again, "ED_02")) == was);
    // Without the pictures (another release), or without a ROM: nothing shown.
    stop = false, seen.clear();
    auto none = spirit_files();
    none.erase("English/Screen/tex2d.bin");
    write(p, rom(none));
    CHECK(!la::make("st", p, game, 0, 1, work, see) && !la::make("st", dir / "none.nds", game, 0, 1, work, see) && !la::make("zz", p, game, 0, 1, work, see));
    CHECK(seen.empty());
    // Phantom Hourglass: whichever's turn it is.
    const fs::path ph = dir / "ph", q = dir / "ph.nds";
    write(q, rom(hourglass_files()));
    for (int turn = 0; turn < 3; turn++) {
        stop = false, seen.clear();
        CHECK(!la::make("ph", q, ph, turn, 3, work, see_once));
        CHECK(seen.size() == 1 && !seen[0].second);
    }
    write(ph / "save.bin", {1});
    write(la::cache_file(ph, "0", "x"), {1});
    la::remove(ph);
    CHECK(!fs::exists(ph / la::kFolder) && fs::exists(ph / "save.bin"));
    la::remove(ph);
}

// Without a ROM: each game's own plain picture (4:3, whole, no two alike) and its name on clear.
static void test_plain() {
    const auto at = [](const ntr::RomPicture& p, int x, int y) { return p.argb[size_t(y) * size_t(p.w) + size_t(x)]; };
    ntr::RomPicture scene[2], name[2];
    for (int i = 0; i < 2; i++) {
        const std::string game = i ? "st" : "ph";
        scene[i] = ntr::launcher_plain::scene(game), name[i] = ntr::launcher_plain::name(game);
        CHECK(scene[i].w * 3 == scene[i].h * 4 && scene[i].argb.size() == size_t(scene[i].w) * size_t(scene[i].h));
        for (const uint32_t p : scene[i].argb) CHECK(p >> 24 == 255);
        CHECK(name[i].w > name[i].h * 3 && name[i].argb.size() == size_t(name[i].w) * size_t(name[i].h));
        int solid = 0, clear = 0;
        for (const uint32_t p : name[i].argb) solid += p == 0xFFFAF7ECu, clear += p >> 24 == 0;
        CHECK(solid > name[i].w * name[i].h / 12 && clear > name[i].w);
        for (int x = 0; x < name[i].w; x++) CHECK(at(name[i], x, 0) >> 24 < 60 && at(name[i], x, name[i].h - 1) >> 24 < 60);
    }
    CHECK(scene[0].argb != scene[1].argb && name[0].w > name[1].w);
    CHECK(ntr::launcher_plain::scene("ph").argb == scene[0].argb);  // (the same each time)
}

int main() {
    const fs::path dir = fs::temp_directory_path() / ("ntr_launcher_art_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir / "ph" / la::kFolder);
    test_plain();
    test_turns();
    test_png();
    test_read(dir);
    test_key(dir);
    test_upscale();
    test_make(dir);
    fs::remove_all(dir);
    std::puts("launcher_art: ok");
}
