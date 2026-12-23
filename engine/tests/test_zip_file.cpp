// A zip read one file at a time (zip_file.hpp): stored and deflated entries, comments, and every way to cut one short.
#include "zip_file.hpp"

#include <chrono>
#include <cstdio>
#include <fstream>

namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x), failures++; \
    } while (0)

using Bytes = std::vector<uint8_t>;
static void p16(Bytes& b, uint32_t v) { b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8)); }
static void p32(Bytes& b, uint32_t v) { p16(b, v), p16(b, v >> 16); }

struct In {
    std::string name;
    uint32_t method;
    Bytes packed;
    uint32_t size;
    uint32_t flags = 0;
};

static Bytes make_zip(const std::vector<In>& files, const std::string& comment) {
    Bytes z, dir;
    for (const In& f : files) {
        const uint32_t local = uint32_t(z.size());
        p32(z, 0x04034b50), p16(z, 20), p16(z, f.flags), p16(z, f.method), p32(z, 0), p32(z, 0);
        p32(z, uint32_t(f.packed.size())), p32(z, f.size), p16(z, uint32_t(f.name.size())), p16(z, 3);
        z.insert(z.end(), f.name.begin(), f.name.end()), z.insert(z.end(), {1, 2, 3});  // (an extra field)
        z.insert(z.end(), f.packed.begin(), f.packed.end());
        p32(dir, 0x02014b50), p16(dir, 20), p16(dir, 20), p16(dir, f.flags), p16(dir, f.method), p32(dir, 0), p32(dir, 0);
        p32(dir, uint32_t(f.packed.size())), p32(dir, f.size), p16(dir, uint32_t(f.name.size())), p16(dir, 2), p16(dir, 1);
        p16(dir, 0), p16(dir, 0), p32(dir, 0), p32(dir, local);
        dir.insert(dir.end(), f.name.begin(), f.name.end()), dir.insert(dir.end(), {9, 9, 9});
    }
    const uint32_t at = uint32_t(z.size());
    z.insert(z.end(), dir.begin(), dir.end());
    p32(z, 0x06054b50), p16(z, 0), p16(z, 0), p16(z, uint32_t(files.size())), p16(z, uint32_t(files.size()));
    p32(z, uint32_t(dir.size())), p32(z, at), p16(z, uint32_t(comment.size()));
    z.insert(z.end(), comment.begin(), comment.end());
    return z;
}

int main() {
    const fs::path p = fs::temp_directory_path() / ("test_zip_file_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".zip");
    const auto put = [&](const Bytes& b, size_t n) {
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(b.data()), std::streamsize(n));
    };
    const Bytes hello = {'h', 'e', 'l', 'l', 'o'};
    const Bytes deflated = {0xCB, 0x48, 0xCD, 0xC9, 0xC9, 0x07, 0x00};  // "hello", fixed codes
    const Bytes zip = make_zip({{"pack/", 0, {}, 0}, {"pack/a.png", 0, hello, 5}, {"pack\\sub\\b.png", 8, deflated, 5},
                                {"secret.png", 0, hello, 5, 1}, {"wrong.png", 8, deflated, 6}, {"other.png", 12, hello, 5}}, "a comment");
    std::vector<ntr::ZipItem> items;
    std::string error;
    Bytes got;
    put(zip, zip.size());
    CHECK(ntr::list_zip(p, items, error) && items.size() == 5);
    if (items.size() == 5) {
        CHECK(items[0].name == "pack/a.png" && ntr::read_zip_item(p, items[0].at, got) && got == hello);
        CHECK(items[1].name == "pack/sub/b.png" && ntr::read_zip_item(p, items[1].at, got) && got == hello);
        CHECK(!ntr::read_zip_item(p, items[2].at, got));  // encrypted
        CHECK(!ntr::read_zip_item(p, items[3].at, got));  // not the size it says
        CHECK(!ntr::read_zip_item(p, items[4].at, got));  // packed another way
        CHECK(!ntr::read_zip_item(p, items[0].at + 1, got) && !ntr::read_zip_item(p, zip.size() * 2, got));
    }
    for (size_t n = 0; n < zip.size() - 9; n++) {  // cut short anywhere: said so, or read as far as it is whole
        put(zip, n);
        CHECK(!ntr::list_zip(p, items, error));
        ntr::read_zip_item(p, 0, got);
    }
    for (size_t i = 0; i < zip.size(); i++) {  // any byte damaged: no crash
        Bytes bad = zip;
        bad[i] ^= 0xFF;
        put(bad, bad.size());
        if (ntr::list_zip(p, items, error))
            for (const auto& z : items) ntr::read_zip_item(p, z.at, got);
    }
    fs::remove(p);
    CHECK(!ntr::list_zip(p, items, error));
    CHECK(!ntr::read_zip_item(p, 0, got));
    return failures != 0;
}
