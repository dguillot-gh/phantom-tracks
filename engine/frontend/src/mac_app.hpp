// Where the program and its files are on a Mac: PhantomTracks.app/Contents/MacOS/PhantomTracks, with the packed clang in
// Contents/Resources/clang.
#pragma once
#ifdef __APPLE__

#include <mach-o/dyld.h>

#include <cstdint>
#include <filesystem>
#include <string>

namespace ntr::mac_app {

namespace fs = std::filesystem;

inline fs::path exe_path() {
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buf(size, '\0');
    if (size == 0 || _NSGetExecutablePath(buf.data(), &size) != 0) return {};
    std::error_code ec;
    const fs::path p = fs::weakly_canonical(fs::path(buf.c_str()), ec);
    return ec ? fs::path(buf.c_str()) : p;
}

// The folder the player sees the app in (the one with PhantomTracks.app), or the program's own folder outside an app.
inline fs::path program_folder(const fs::path& exe_dir) {
    const fs::path contents = exe_dir.parent_path(), app = contents.parent_path();
    if (exe_dir.filename() == "MacOS" && contents.filename() == "Contents" && app.extension() == ".app")
        return app.parent_path();
    return exe_dir;
}

inline fs::path clang_folder() { return exe_path().parent_path().parent_path() / "Resources" / "clang"; }

}  // namespace ntr::mac_app

#endif
