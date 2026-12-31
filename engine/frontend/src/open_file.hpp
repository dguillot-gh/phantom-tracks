// Keep the native path all the way to the C runtime, even without the UTF-8 manifest.
#pragma once

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

namespace ntr {

inline std::FILE* open_file(const std::filesystem::path& path, const char* mode) {
#ifdef _WIN32
    const std::wstring wide(mode, mode + std::strlen(mode));
    return _wfopen(path.c_str(), wide.c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}

}  // namespace ntr
