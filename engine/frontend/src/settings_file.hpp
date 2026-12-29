#pragma once
// Writes a settings file only when its text changed, and never half: into a file beside it, which then takes its place.
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

namespace ntr {

enum class FileWrite { Same, Written, Failed };  // (Failed: the old file is whole, the new text is not on the disk)

// On Windows a file that another program has open (a virus scanner, the search index) cannot be replaced or written.
// That lasts a few ms as a rule, so a write that fails is tried again, for some 100 ms in all (by the clock: with a
// scanner at work a single try can take long).
inline FileWrite write_if_changed(const std::filesystem::path& path, const std::string& text) {
    if (std::ifstream old(path); old && std::string(std::istreambuf_iterator<char>(old), {}) == text) return FileWrite::Same;
    std::filesystem::path part = path;
    part += ".part";
    std::error_code ec;
    bool ready = false;  // (the file beside it is written: once is enough)
    const auto attempt = [&] {
        if (!ready) {
            std::ofstream f(part, std::ios::trunc);
            f << text;
            f.close();
            if (!f) return false;
            ready = true;
        }
        std::filesystem::rename(part, path, ec);
        return !ec;
    };
    if (attempt()) return FileWrite::Written;
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
    do {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        if (attempt()) return FileWrite::Written;
    } while (std::chrono::steady_clock::now() < end);
    std::filesystem::remove(part, ec);
    return FileWrite::Failed;
}

}  // namespace ntr
