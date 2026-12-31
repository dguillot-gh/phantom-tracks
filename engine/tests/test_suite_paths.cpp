// Portable mode (frontend/src/suite_paths.hpp): which data folder the PC launcher picks, and the copy into a portable
// folder (what it carries, what it leaves, which copy wins, overlapping folders, and a copy cut short).
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "suite_paths.hpp"

namespace fs = std::filesystem;
namespace sp = ntr::suite_paths;

// (not assert: the tests run in Release builds too, where NDEBUG turns assert off)
static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x), failures++; \
    } while (0)

static void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

static std::string read(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static void test_resolve(const fs::path& tmp) {
    const fs::path prog = tmp / "usb" / "PhantomTracks", user = tmp / "home" / "PhantomTracks";
    fs::create_directories(prog);

    // No marker: the per-user folder.
    auto r = sp::resolve({}, prog, user);
    CHECK(r.kind == sp::RootKind::PerUser && r.path == user);

    // portable.txt beside the program: data/ beside it.
    write(prog / "portable.txt", "x");
    r = sp::resolve({}, prog, user);
    CHECK(r.kind == sp::RootKind::Portable && r.path == prog / "data");

    // --data-dir still wins.
    r = sp::resolve(tmp / "elsewhere", prog, user);
    CHECK(r.kind == sp::RootKind::CommandLine && r.path == tmp / "elsewhere");

    // A folder named portable.txt is not the marker.
    const fs::path prog2 = tmp / "prog2";
    fs::create_directories(prog2 / "portable.txt");
    CHECK(!sp::is_portable(prog2));
    CHECK(!sp::is_portable({}));
}

static void test_program_folder() {
    CHECK(sp::program_folder("/opt/pt", nullptr) == fs::path("/opt/pt"));
    CHECK(sp::program_folder("/opt/pt", "") == fs::path("/opt/pt"));
    // An AppImage: the folder of the .AppImage file, not the read-only mount it runs from.
    CHECK(sp::program_folder("/tmp/.mount_PhantoXYZ/usr/bin", "/media/usb/PhantomTracks-x86_64.AppImage") ==
           fs::path("/media/usb"));
    // A macOS .app bundle: the folder containing the .app, not Contents/MacOS inside it.
    CHECK(sp::program_folder("/Volumes/USB/PhantomTracks.app/Contents/MacOS", nullptr) == fs::path("/Volumes/USB"));
}

static void test_skip() {
    CHECK(sp::skip_for_portable("runtime/abc123/PhantomHourglass.exe"));
    CHECK(sp::skip_for_portable("updates/PhantomTracks.exe"));
    CHECK(sp::skip_for_portable("games/ph/build_work/gen/funcs_000.c"));
    CHECK(sp::skip_for_portable("games/st/toolchain_tmp/rt/ntr/recomp.h"));
    CHECK(sp::skip_for_portable("games/ph/opt/gen/funcs_000.c"));
    CHECK(!sp::skip_for_portable("shared.ini"));
    CHECK(!sp::skip_for_portable("games/ph/saves/AZEE.sav"));
    CHECK(!sp::skip_for_portable("games/ph/rom/ph.nds"));
    CHECK(!sp::skip_for_portable("games/ph/game/ph_game.dll"));
    CHECK(!sp::skip_for_portable(""));
}

static void test_copy(const fs::path& tmp) {
    const fs::path from = tmp / "pc", to = tmp / "usb" / "data";
    write(from / "shared.ini", "scale=3\n");
    write(from / "games/ph/settings.ini", "renderer=gl\n");
    write(from / "games/ph/saves/AZEE.sav", "pc save");
    write(from / "games/ph/rom/ph.nds", std::string(4096, 'r'));
    write(from / "games/ph/game/ph_game.dll", "module");
    write(from / "games/st/states/1.state", "state");
    write(from / "runtime/abcdef123456/PhantomHourglass.exe", "exe");
    write(from / "updates/PhantomTracks.exe", "update");
    write(from / "games/ph/build_work/gen/funcs_000.c", "scratch");
    // The portable copy already has a newer save: it stays.
    write(to / "games/ph/saves/AZEE.sav", "usb save");

    std::atomic<int> pct{-1};
    const std::string err = sp::copy_data(from, to, &pct);
    CHECK(err.empty());
    CHECK(pct == 100);
    CHECK(read(to / "shared.ini") == "scale=3\n");
    CHECK(read(to / "games/ph/settings.ini") == "renderer=gl\n");
    CHECK(read(to / "games/ph/saves/AZEE.sav") == "usb save");
    CHECK(read(to / "games/ph/rom/ph.nds").size() == 4096);
    CHECK(read(to / "games/ph/game/ph_game.dll") == "module");
    CHECK(read(to / "games/st/states/1.state") == "state");
    CHECK(!fs::exists(to / "runtime"));
    CHECK(!fs::exists(to / "updates"));
    CHECK(!fs::exists(to / "games/ph/build_work"));
    // No half-copied files left behind, and the source is untouched.
    for (const auto& e : fs::recursive_directory_iterator(to)) CHECK(e.path().extension() != ".part");
    CHECK(read(from / "games/ph/saves/AZEE.sav") == "pc save");
    CHECK(fs::exists(from / "runtime/abcdef123456/PhantomHourglass.exe"));

    // Copying again changes nothing; copying from a folder that is not there is not an error.
    CHECK(sp::copy_data(from, to).empty());
    CHECK(sp::copy_data(tmp / "missing", to).empty());
}


static void test_overlap(const fs::path& tmp) {
    const fs::path from = tmp / "overlap" / "pc";
    write(from / "games/ph/saves/AZEE.sav", "pc save");
    // The destination inside the source copied into itself, level after level. It is refused, and nothing is made.
    CHECK(!sp::copy_data(from, from / "PhantomTracks" / "data").empty());
    CHECK(!fs::exists(from / "PhantomTracks"));
    // The same folder (spelled with a .. in it), and a source inside the destination, are refused too.
    CHECK(!sp::copy_refusal(from, from / "games" / "..").empty());
    CHECK(!sp::copy_refusal(from, tmp / "overlap").empty());
    // A folder whose name only starts the same is not inside it.
    CHECK(sp::copy_refusal(from, tmp / "overlap" / "pc2" / "data").empty());
    CHECK(sp::copy_data(from, tmp / "overlap" / "pc2" / "data").empty());
    CHECK(read(tmp / "overlap" / "pc2" / "data" / "games/ph/saves/AZEE.sav") == "pc save");
}

static void test_which_copy(const fs::path& tmp) {
    const fs::path from = tmp / "choice" / "pc", to = tmp / "choice" / "usb" / "data";
    write(from / "shared.ini", "scale=4\n");
    write(from / "games/ph/saves/AZEE.sav", "newer pc save");
    write(from / "games/st/saves/BKIE.sav", "pc st save");
    CHECK(!sp::has_saves(to));
    write(to / "games/ph/settings.ini", "renderer=gl\n");  // (settings alone are not saves)
    CHECK(!sp::has_saves(to));
    write(to / "shared.ini", "scale=3\n");
    write(to / "games/ph/saves/AZEE.sav", "older portable save");
    write(to / "games/ph/states/resume.state", "portable only");
    CHECK(sp::has_saves(to));

    // Keep portable: what is there stays, only what is missing arrives.
    CHECK(sp::copy_data(from, to).empty());
    CHECK(read(to / "games/ph/saves/AZEE.sav") == "older portable save");
    CHECK(read(to / "games/st/saves/BKIE.sav") == "pc st save");
    CHECK(!fs::exists(to / "portable-backup"));

    // Use this PC's, after being asked: matching files are the PC's, the portable ones they replaced are set
    // aside whole, a file only in the portable copy stays, and the PC copy is untouched.
    CHECK(sp::copy_data(from, to, nullptr, sp::ExistingFiles::ReplaceWithBackup).empty());
    CHECK(read(to / "games/ph/saves/AZEE.sav") == "newer pc save");
    CHECK(read(to / "shared.ini") == "scale=4\n");
    CHECK(read(to / "portable-backup/games/ph/saves/AZEE.sav") == "older portable save");
    CHECK(read(to / "portable-backup/shared.ini") == "scale=3\n");
    CHECK(read(to / "games/ph/states/resume.state") == "portable only");
    CHECK(read(from / "games/ph/saves/AZEE.sav") == "newer pc save");
    CHECK(!sp::copy_incomplete(to));

    // A second such choice does not overwrite the first backup.
    write(from / "games/ph/saves/AZEE.sav", "newest pc save");
    CHECK(sp::copy_data(from, to, nullptr, sp::ExistingFiles::ReplaceWithBackup).empty());
    CHECK(read(to / "games/ph/saves/AZEE.sav") == "newest pc save");
    CHECK(read(to / "portable-backup/games/ph/saves/AZEE.sav") == "older portable save");
    CHECK(read(to / "portable-backup-2/games/ph/saves/AZEE.sav") == "newer pc save");
}

static void test_cut_short(const fs::path& tmp) {
    const fs::path from = tmp / "retry" / "pc", to = tmp / "retry" / "usb" / "data";
    write(from / "shared.ini", "scale=3\n");
    write(from / "games/ph/saves/AZEE.sav", "pc save");
    CHECK(sp::should_offer_copy(to, from));  // (a new, empty portable folder)

    // A copy that fails partway (here a file sits where games/ has to go): the marker stays, so the offer comes
    // back even though the folder is no longer empty.
    write(to / "games", "in the way");
    CHECK(!sp::copy_data(from, to).empty());
    CHECK(sp::copy_incomplete(to));
    CHECK(sp::should_offer_copy(to, from));

    // The retry finishes it and takes the marker away; a finished folder is not offered again.
    fs::remove(to / "games");
    CHECK(sp::copy_data(from, to).empty());
    CHECK(read(to / "games/ph/saves/AZEE.sav") == "pc save");
    CHECK(!sp::copy_incomplete(to));
    CHECK(!sp::should_offer_copy(to, from));

    // A folder started empty in, and played in since, has no marker and is not offered the copy again.
    const fs::path empty = tmp / "retry" / "empty" / "data";
    write(empty / "games/ph/settings.ini", "renderer=gl\n");
    CHECK(!sp::should_offer_copy(empty, from));
    // Nothing on this PC to copy: no offer either.
    CHECK(!sp::should_offer_copy(tmp / "retry" / "fresh", tmp / "retry" / "missing"));
}

static void test_marker(const fs::path& tmp) {
    const fs::path prog = tmp / "marker";
    fs::create_directories(prog);
    CHECK(sp::write_marker(prog).empty());
    CHECK(sp::is_portable(prog));
    CHECK(!fs::exists(prog / ".portable-write-test"));
    CHECK(!sp::write_marker(tmp / "no" / "such" / "folder").empty());
}

int main() {
    const fs::path tmp = fs::temp_directory_path() / ("ntr_suite_paths_" + std::to_string(std::rand()));
    fs::remove_all(tmp);
    fs::create_directories(tmp);
    test_resolve(tmp);
    test_program_folder();
    test_skip();
    test_copy(tmp);
    test_overlap(tmp);
    test_which_copy(tmp);
    test_cut_short(tmp);
    test_marker(tmp);
    fs::remove_all(tmp);
    if (failures) return 1;
    std::printf("suite_paths: all passed\n");
    return 0;
}
