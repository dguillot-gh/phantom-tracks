// A .zip read one file at a time (zip_file.hpp).
#include "zip_file.hpp"

#include <algorithm>
#include <fstream>

#include "save_pack.hpp"  // (inflate)

namespace ntr {
namespace {

constexpr uint64_t kMaxItem = 64u << 20;

uint32_t le16(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8; }
uint32_t le32(const uint8_t* p) { return le16(p) | le16(p + 2) << 16; }

struct File {
    std::ifstream in;
    uint64_t size = 0;
    explicit File(const std::filesystem::path& p) : in(p, std::ios::binary | std::ios::ate) {
        if (in) size = uint64_t(in.tellg());
    }
    bool read(uint64_t at, uint64_t n, std::vector<uint8_t>& out) {
        if (!in || at > size || size - at < n) return false;
        out.resize(size_t(n));
        in.seekg(std::streamoff(at));
        in.read(reinterpret_cast<char*>(out.data()), std::streamsize(n));
        return bool(in);
    }
};

}  // namespace

bool list_zip(const std::filesystem::path& zip, std::vector<ZipItem>& out, std::string& error) {
    out.clear();
    File f(zip);
    if (!f.in) return error = "cannot open it", false;
    // The end of central directory record: at most 64 KB of comment after it.
    std::vector<uint8_t> d;
    const uint64_t tail = std::min<uint64_t>(f.size, 22 + 0xFFFF);
    if (tail < 22 || !f.read(f.size - tail, tail, d)) return error = "not a zip file", false;
    size_t end = d.size();
    for (size_t i = d.size() - 22 + 1; i-- > 0;)
        if (le32(&d[i]) == 0x06054b50u) {
            end = i;
            break;
        }
    if (end == d.size()) return error = "not a zip file", false;
    const uint32_t entries = le16(&d[end + 10]);
    const uint64_t size = le32(&d[end + 12]), start = le32(&d[end + 16]);
    if (entries == 0xFFFF || start == 0xFFFFFFFFu) return error = "too large (zip64)", false;
    if (!f.read(start, size, d)) return error = "its directory is damaged", false;
    size_t at = 0;
    for (uint32_t e = 0; e < entries; e++) {
        if (d.size() - at < 46 || le32(&d[at]) != 0x02014b50u) return error = "its directory is damaged", false;
        const size_t name = le16(&d[at + 28]), all = 46 + name + le16(&d[at + 30]) + le16(&d[at + 32]);
        if (d.size() - at < all) return error = "its directory is damaged", false;
        ZipItem z{std::string(reinterpret_cast<const char*>(&d[at + 46]), name), start + at};
        std::replace(z.name.begin(), z.name.end(), '\\', '/');
        if (!z.name.empty() && z.name.back() != '/') out.push_back(std::move(z));
        at += all;
    }
    return true;
}

bool read_zip_item(const std::filesystem::path& zip, uint64_t at, std::vector<uint8_t>& out) {
    File f(zip);
    std::vector<uint8_t> d;
    if (!f.read(at, 46, d) || le32(&d[0]) != 0x02014b50u) return false;
    const uint32_t flags = le16(&d[8]), method = le16(&d[10]);
    const uint64_t packed = le32(&d[20]), size = le32(&d[24]), local = le32(&d[42]);
    if ((flags & 1) || size > kMaxItem || packed > kMaxItem) return false;  // (1: encrypted)
    if (!f.read(local, 30, d) || le32(&d[0]) != 0x04034b50u) return false;
    const uint64_t data = local + 30 + le16(&d[26]) + le16(&d[28]);
    if (method == 0) return packed == size && f.read(data, size, out);
    return method == 8 && f.read(data, packed, d) && dev::inflate(d.data(), d.size(), out, size_t(size)) && out.size() == size;
}

}  // namespace ntr
