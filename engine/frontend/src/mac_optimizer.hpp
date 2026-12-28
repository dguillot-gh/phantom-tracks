// The game build on a Mac (first-run setup): the recompiler's C is compiled with the clang packed in the app
// (Contents/Resources/clang: suite/macos/pack_clang.py), several files at a time, and linked with lld into
// game/lib<game>_game.dylib. lld signs it for this Mac (ad hoc), which Apple silicon asks of any code it loads.
// The same functions as pc_optimizer.hpp. There is no TinyCC build to fall back on here.
#pragma once

#include <filesystem>
#include <string>

namespace ntr {

// Uses the clang in this folder instead of the app's own (for tests).
void set_mac_clang_dir(const std::filesystem::path& dir);

// The linker's list of what the game may take from the system (memcpy and friends), so no Apple SDK is needed.
std::string mac_system_tbd(const std::string& arch);

}  // namespace ntr
