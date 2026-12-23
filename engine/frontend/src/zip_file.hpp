// A .zip on disk read one file at a time: its directory first, then only the entries asked for (a texture pack can be
// hundreds of MB). save_pack.hpp's read_zip unpacks a small one whole. No SDL or game needed (tests/test_zip_file.cpp).
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ntr {

struct ZipItem {
    std::string name;  // the path in the zip, '/' between folders
    uint64_t at = 0;   // where its directory entry is, for read_zip_item
};
// The files in the zip (not its folders). False, with `error` set, if it is not a zip or is damaged (no zip64).
bool list_zip(const std::filesystem::path& zip, std::vector<ZipItem>& out, std::string& error);
// One of them, stored or deflated, at most 64 MB. False if it cannot be read.
bool read_zip_item(const std::filesystem::path& zip, uint64_t at, std::vector<uint8_t>& out);

}  // namespace ntr
