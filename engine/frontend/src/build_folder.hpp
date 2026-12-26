// The folder a clang build works in (data/opt: gen/, inc/, rt/, obj/, clang/), before and after the build. Header only,
// so test_build_folder can check it without SDL or clang.
#pragma once

#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>

namespace ntr::build_folder {

namespace fs = std::filesystem;

// Removes `dir` and everything in it. Windows can hold a program that just ran for a moment (a virus scanner looking at
// clang.exe), and one remove_all stops at the first thing it cannot remove, so this tries again for up to `wait`.
// "" when the folder is gone, else what is in the way.
inline std::string clear(const fs::path& dir, std::chrono::milliseconds wait = std::chrono::milliseconds(3000)) {
    const auto end = std::chrono::steady_clock::now() + wait;
    for (;;) {
        std::error_code ec, exists_ec;
        fs::remove_all(dir, ec);
        if (!fs::exists(dir, exists_ec) && !exists_ec) return "";
        if (std::chrono::steady_clock::now() >= end) {
            const auto s = dir.u8string();
            return "cannot clear " + std::string(s.begin(), s.end()) + (ec ? ": " + ec.message() : "");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

// Moves the unpacked toolchain's headers next to the C: tools/tcc/include to opt/inc, tools/rt to opt/rt. "" when both
// are there, else what went wrong: a build must never go on with another version's headers.
inline std::string take_headers(const fs::path& tools, const fs::path& opt) {
    std::error_code ec;
    fs::create_directories(opt, ec);
    if (!ec) fs::rename(tools / "tcc" / "include", opt / "inc", ec);
    if (!ec) fs::rename(tools / "rt", opt / "rt", ec);
    return ec ? "cannot keep the compiler's headers: " + ec.message() : "";
}

}  // namespace ntr::build_folder
