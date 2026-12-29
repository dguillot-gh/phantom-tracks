// The settings file: written only when its text changed, whole or not at all, also while another program has it open.
#undef NDEBUG  // (a Release test must still run the assertions)
#include <atomic>
#include <cassert>
#include <cstdio>

#include "settings_file.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace fs = std::filesystem;
using ntr::FileWrite;
using Clock = std::chrono::steady_clock;

static std::string read(const fs::path& p) {
    std::ifstream f(p);
    return {std::istreambuf_iterator<char>(f), {}};
}

static void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// (a folder just emptied can be busy for a moment too)
static void fresh_folder(const fs::path& dir) {
    std::error_code ec;
    for (int i = 0; i < 100; i++) {
        fs::remove_all(dir, ec);
        if (!ec && fs::create_directories(dir, ec)) return;
        sleep_ms(20);
    }
    assert(!"the test's folder cannot be made");
}

// Written, at the latest by a later save: a real scanner on the test machine can block one of them.
static bool stored(const fs::path& p, const std::string& text) {
    FileWrite r = FileWrite::Failed;
    for (int i = 0; i < 5 && r == FileWrite::Failed; i++) r = ntr::write_if_changed(p, text);
    return r == FileWrite::Written;
}

#ifdef _WIN32
// Another program that has the file open, as a reader does: others may read and write it, but not replace it.
static HANDLE hold(const fs::path& p) {
    const HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    assert(h != INVALID_HANDLE_VALUE);
    return h;
}

static void test_held(const fs::path& file, const fs::path& part) {
    assert(stored(file, "music_volume=60\n"));
    // For a moment: the write waits for it and is made. (A real scanner can come
    // after it and stay longer than a write waits, about one time in 2000 here: then once more, as a later save does.)
    HANDLE h;
    for (int i = 0;; i++) {
        const std::string text = "music_volume=70\ntry=" + std::to_string(i) + "\n", old = read(file);
        h = hold(file);
        std::atomic<bool> gone{false};
        std::thread other([&] {
            sleep_ms(20);
            gone = true;
            CloseHandle(h);
        });
        const FileWrite result = ntr::write_if_changed(file, text);
        const bool waited = gone;
        other.join();
        assert(read(file) == (result == FileWrite::Written ? text : old) && !fs::exists(part));
        if (result == FileWrite::Written) {
            assert(waited);
            break;
        }
        assert(i < 50);
    }
    const std::string kept = read(file);
    // For good: given up soon, said so, the old file whole.
    h = hold(file);
    const auto t0 = Clock::now();
    assert(ntr::write_if_changed(file, "music_volume=80\n") == FileWrite::Failed);
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
    assert(read(file) == kept);
    std::printf("held for good: given up after %d ms\n", int(took));
    assert(took >= 100 && took < 2000);  // (some 110 ms; a busy test machine may add to it)
    // The same text again, once the file is free: not taken for saved, so written now.
    CloseHandle(h);
    assert(stored(file, "music_volume=80\n"));
    assert(read(file) == "music_volume=80\n" && !fs::exists(part));
}
#endif

int main() {
    const fs::path dir = fs::current_path() / "settings-file-test", file = dir / "settings.ini", part = dir / "settings.ini.part";
    fresh_folder(dir);
    assert(stored(file, "music_volume=100\nsfx_volume=100\n"));
    assert(ntr::write_if_changed(file, "music_volume=100\nsfx_volume=100\n") == FileWrite::Same);
    assert(stored(file, "music_volume=30\n"));  // (shorter: nothing of the old one stays)
    assert(read(file) == "music_volume=30\n" && !fs::exists(part));
#ifdef _WIN32
    test_held(file, part);
#endif
    // A write that cannot be made leaves the file as it was.
    const std::string before = read(file);
    fs::create_directories(part / "in the way");
    assert(ntr::write_if_changed(file, "music_volume=50\n") == FileWrite::Failed);
    assert(read(file) == before);
    std::error_code ec;
    fs::remove_all(dir, ec);
    std::puts("settings file: ok");
}
