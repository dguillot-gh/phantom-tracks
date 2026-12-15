// A file written whole or not at all: through a temporary one beside it, so a crash, a full disk or a file that may not
// be changed never leaves a half-written save or settings file (nor the temporary one).
// Ported from Vizpok/phantom-hourglass-recomp (pc-improvements: frontend/src/file_write.hpp).
// Header only, standard library only (engine/tests/test_file_write.cpp).
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <vector>

namespace ntr {

// Writes `size` bytes of `data` to `p` (creating its folders) via `p` + ".tmp", renamed over `p` once it is all
// there. True: written; false: `p` is as it was and the temporary file is gone.
inline bool write_file_atomic(const std::filesystem::path& p, const char* data, size_t size) {
    std::error_code ec;
    if (!p.parent_path().empty()) std::filesystem::create_directories(p.parent_path(), ec);
    std::filesystem::path tmp = p;
    tmp += ".tmp";
    bool ok = false;
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        if (size > 0) f.write(data, std::streamsize(size));
        f.close();  // (the last of it is written here: a full disk may say so only now)
        ok = !f.fail();
    }
    // (and as much is there as was written)
    if (ok) ok = std::filesystem::file_size(tmp, ec) == size && !ec;
    if (ok) {
        std::filesystem::rename(tmp, p, ec);
        ok = !ec;
    }
    if (!ok) std::filesystem::remove(tmp, ec);
    return ok;
}

inline bool write_file_atomic(const std::filesystem::path& p, const std::vector<uint8_t>& data) {
    return write_file_atomic(p, reinterpret_cast<const char*>(data.data()), data.size());
}

inline bool write_file_atomic(const std::filesystem::path& p, std::string_view text) {
    return write_file_atomic(p, text.data(), text.size());
}

}  // namespace ntr
