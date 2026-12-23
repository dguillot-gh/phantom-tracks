// Texture packs (ntr/texture_pack.hpp): names, transparency, smaller levels, reading in the background, a pack larger
// than its memory, files that cannot be read, a folder read again, and the game's textures written out.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>
#include <thread>

#include "ntr/texture_pack.hpp"

namespace fs = std::filesystem;
using namespace ntr;

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x), failures++; \
    } while (0)

static std::vector<uint8_t> solid(uint32_t w, uint32_t h, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    std::vector<uint8_t> v;
    for (uint32_t i = 0; i < w * h; i++) v.insert(v.end(), {r, g, b, a});
    return v;
}

static bool wait_for(TexturePack& p, uint64_t id) {
    for (int i = 0; i < 2000; i++) {
        if (p.poll() && p.arrived(id)) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

static void names() {
    auto a = solid(8, 8, 10, 20, 30, 31);
    const uint64_t id = texture_id(a.data(), 8, 8);
    CHECK(id == 0xFA321B66EB1F73C0ull);  // (the packs' files: this must never change)
    CHECK(id != texture_id(a.data(), 4, 16));
    auto b = a;
    b[5]++;
    CHECK(id != texture_id(b.data(), 8, 8));
    a[3] = 0, b = a;
    b[0] = 63;  // a clear texel's colour does not show
    CHECK(texture_id(a.data(), 8, 8) == texture_id(b.data(), 8, 8));

    CHECK(texture_file_name(0x12AB, 64, 32) == "64x32_00000000000012ab.png");
    CHECK(texture_id_of(texture_file_name(id, 8, 8)) == id);
    CHECK(texture_id_of("a/b/grass_00000000000012AB.PNG") == 0x12AB);
    CHECK(texture_id_of("00000000000012ab.png") == 0x12AB);
    CHECK(texture_id_of("x00000000000012ab.png") == 0);
    CHECK(texture_id_of("64x32_00000000000012ag.png") == 0);
    CHECK(texture_id_of("64x32_00000000000012ab.jpg") == 0);
    CHECK(texture_id_of("12ab.png") == 0);
    CHECK(texture_id_of("Pack\\a_00000000000012ab.png") == 0x12AB);
    CHECK(texture_id_of("__MACOSX/a/._x_00000000000012ab.png") == 0);
}

static void pictures() {
    auto t = solid(8, 8, 0, 0, 0, 31);
    CHECK(texture_alpha(t.data(), 8, 8) == TextureAlpha::Solid);
    t[3] = 0;
    CHECK(texture_alpha(t.data(), 8, 8) == TextureAlpha::CutOut);
    t[7] = 12;
    CHECK(texture_alpha(t.data(), 8, 8) == TextureAlpha::Soft);

    auto p = make_texture_picture(solid(16, 4, 255, 128, 0, 100), 16, 4, TextureAlpha::Solid, 1024);
    CHECK(p.width == 16 && p.height == 4 && p.levels.size() == 5);  // 16x4 8x2 4x1 2x1 1x1
    CHECK(p.levels[0].size() == 16 * 4 * 4 && p.levels[1].size() == 8 * 2 * 4 && p.levels[2].size() == 4 * 4);
    CHECK(p.levels[4].size() == 4);
    for (const auto& l : p.levels) CHECK(l[0] == 63 && l[1] == 32 && l[2] == 0 && l[3] == 31);
    p = make_texture_picture(solid(64, 32, 1, 1, 1, 100), 64, 32, TextureAlpha::Soft, 16);
    CHECK(p.width == 16 && p.height == 8 && p.levels[0][3] == 12);
    p = make_texture_picture(solid(5, 3, 255, 255, 255, 255), 5, 3, TextureAlpha::Soft, 1024);  // odd sides
    CHECK(p.levels.size() == 3 && p.levels[1].size() == 2 * 1 * 4 && p.levels[2].size() == 4 && p.levels[2][0] == 63);
    // A cut-out's edge: the clear half's colour does not bleed into the smaller level, and it stays on / off.
    auto half = solid(2, 2, 255, 0, 0, 255);
    half[4] = 0, half[5] = 255, half[7] = 0, half[12] = 0, half[13] = 255, half[15] = 0;
    p = make_texture_picture(half, 2, 2, TextureAlpha::CutOut, 1024);
    CHECK(p.levels[1][0] == 63 && p.levels[1][1] == 0 && p.levels[1][3] == 31);
    CHECK(make_texture_picture({}, 0, 0, TextureAlpha::Solid, 1024).levels.empty());
    CHECK(make_texture_picture(solid(2, 2, 0, 0, 0, 0), 4, 4, TextureAlpha::Solid, 1024).levels.empty());
}

int main() {
    names();
    pictures();

    const fs::path dir = fs::temp_directory_path() / ("test_texture_pack_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir / "pack" / "sub");
    std::vector<std::vector<uint8_t>> tex;
    for (uint8_t i = 0; i < 4; i++) tex.push_back(solid(8, 8, i, 0, 0, 31));
    const auto id = [&](int i) { return texture_id(tex[size_t(i)].data(), 8, 8); };
    const auto touch = [&](const fs::path& p) { std::ofstream(p) << "x"; };
    touch(dir / "pack" / texture_file_name(id(0), 8, 8));
    touch(dir / "pack" / "sub" / texture_file_name(id(1), 8, 8));
    touch(dir / "pack" / ("broken_" + texture_file_name(id(2), 8, 8).substr(4)));
    touch(dir / "pack" / "readme.txt");
    touch(dir / "pack" / "More.ZIP");

    std::atomic<int> loads{0}, saves{0};
    std::map<std::string, std::vector<uint8_t>> written;
    TexturePackOptions o;
    o.replace = dir / "pack", o.dump = dir / "dump";
    o.memory = 32 * 32 * 4 * 3 / 2;  // one 32 x 32 with its levels, not two
    const auto fifth = solid(8, 8, 5, 0, 0, 31);
    const uint64_t zipped = texture_id(fifth.data(), 8, 8);
    std::string opened;
    o.list_zip = [&](const fs::path& p, std::vector<TextureFile>& out) {
        CHECK(p.filename() == "More.ZIP");
        out.push_back({p, "in/" + texture_file_name(zipped, 8, 8), 77});
        out.push_back({p, "in/" + texture_file_name(id(1), 8, 8), 88});  // (the file on its own goes first)
        out.push_back({p, "in/notes.txt", 99});
    };
    o.load = [&](const TextureFile& f, std::vector<uint8_t>& px, uint32_t& w, uint32_t& h) {
        loads++;
        opened = f.entry;
        CHECK(f.entry.empty() ? f.at == 0 : f.at == 77);
        const fs::path& p = f.file;
        if (p.filename().string().rfind("broken", 0) == 0) return false;
        px = solid(32, 32, 255, 255, 255, 255), w = h = 32;
        return true;
    };
    o.save = [&](const fs::path& p, const std::vector<uint8_t>& px, uint32_t, uint32_t) {
        touch(p);
        written[p.filename().string()] = px;
        saves++;
        return true;
    };
    {
        TexturePack p(o);
        CHECK(p.size() == 4);
        uint64_t wait = 0;
        const auto get = [&](int i, bool changing = false) { return p.get(tex[size_t(i)].data(), 8, 8, changing, wait); };
        CHECK(!get(3) && wait == 0);  // (not in the pack)
        CHECK(!get(0) && wait == id(0));
        CHECK(!get(0) && wait == id(0));  // (asked twice: read once)
        CHECK(wait_for(p, id(0)));
        CHECK(!p.arrived(id(1)));
        const TexturePicture* pic = get(0);
        CHECK(pic && pic->width == 32 && pic->levels.size() == 6 && wait == 0 && loads == 1);
        CHECK(!p.poll() && !p.arrived(id(0)));
        // The second one does not fit beside the first: the first goes, and comes back when asked for.
        CHECK(!get(1) && wait == id(1) && wait_for(p, id(1)));
        CHECK(get(1) && loads == 2);
        CHECK(!get(0) && wait == id(0) && wait_for(p, id(0)) && get(0) && loads == 3);
        // A file that cannot be read: tried once.
        CHECK(!get(2) && wait == id(2));
        for (int i = 0; i < 2000 && p.size() == 4; i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        CHECK(!get(2) && wait == 0 && loads == 4);
        // The picture in use outlives the folder read again.
        pic = get(0);
        fs::remove(dir / "pack" / texture_file_name(id(0), 8, 8));
        CHECK(p.rescan() == 3);
        CHECK(pic && pic->levels[0][0] == 63);
        CHECK(!get(0) && wait == 0);
        // Written out once each, not the ones that keep changing.
        auto moving = solid(8, 8, 9, 9, 9, 31);
        p.get(moving.data(), 8, 8, true, wait);
        for (int i = 0; i < 2000 && saves < 4; i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        get(3);
    }
    CHECK(saves == 4 && written.size() == 4);
    CHECK(fs::exists(dir / "dump" / texture_file_name(id(3), 8, 8)));
    const auto& px = written[texture_file_name(id(3), 8, 8) + ".part"];
    CHECK(px.size() == 8 * 8 * 4 && px[0] == (3 * 255 + 31) / 63 && px[3] == 255);
    {
        TexturePack p(o);  // (there already: not written again)
        uint64_t wait = 0;
        p.get(tex[3].data(), 8, 8, false, wait);
        p.get(tex[1].data(), 8, 8, false, wait);
        CHECK(wait_for(p, id(1)));
        CHECK(saves == 4);
    }
    {
        TexturePack p(o);  // from the .zip
        uint64_t wait = 0;
        CHECK(!p.get(fifth.data(), 8, 8, true, wait) && wait == zipped && wait_for(p, zipped));
        CHECK(p.get(fifth.data(), 8, 8, true, wait) && opened == "in/" + texture_file_name(zipped, 8, 8));
    }
    {
        TexturePack p(o);  // closed with work waiting
        uint64_t wait = 0;
        for (auto& t : tex) p.get(t.data(), 8, 8, false, wait);
    }
    fs::remove_all(dir);
    if (failures) std::fprintf(stderr, "%d failed\n", failures);
    return failures != 0;
}
