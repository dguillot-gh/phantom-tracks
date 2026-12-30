#include "game_module.hpp"

#include <SDL3/SDL.h>

#include "ntr/recomp.h"
#include "game.hpp"
#include "game_info.hpp"
#include "read_ahead.hpp"

namespace ntr {

namespace {
// SDL's paths are UTF-8, on Windows too (path::string() is in the local code page there).
std::filesystem::path from_utf8(const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }
std::string to_utf8(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}
}  // namespace

std::filesystem::path default_module_path() {
#ifdef __ANDROID__
    return "lib" NTR_GAME_SHORT "_game.so";  // (packaged in the APK: the dynamic linker finds it by name in the app's library folder)
#endif
    std::filesystem::path dir = SDL_GetBasePath() ? from_utf8(SDL_GetBasePath()) : std::filesystem::path(".");
#if defined(_WIN32)
    return dir / (NTR_GAME_SHORT "_game.dll");
#elif defined(__APPLE__)
    return dir / ("lib" NTR_GAME_SHORT "_game.dylib");
#else
    return dir / ("lib" NTR_GAME_SHORT "_game.so");
#endif
}

bool load_game_module(const std::filesystem::path& path, ntr::GameCode& code, std::string& rom_sha1, std::string& error) {
    SDL_SharedObject* lib = SDL_LoadObject(to_utf8(path).c_str());
    if (!lib) {
        error = "cannot load the game module " + to_utf8(path) + ": " + SDL_GetError();
        return false;
    }
    auto load = reinterpret_cast<NtrGameLoadFn>(SDL_LoadFunction(lib, NTR_GAME_LOAD_SYMBOL));
    if (!load) {
        error = to_utf8(path) + " is not a game module (no " NTR_GAME_LOAD_SYMBOL ")";
        SDL_UnloadObject(lib);
        return false;
    }
    // The API table must outlive the module's use of it: the module keeps a copy, but keep ours for its life too.
    static NtrHostApi api;
    ntr_fill_host_api(&api);
    api.find_hook = &ntr::game::find_hook;
    const NtrGameInfo* info = load(&api);
    if (!info || info->abi != NTR_ABI_VERSION) {
        error = to_utf8(path) + " was built for another version of this program: rebuild it (python scripts/build.py build)";
        SDL_UnloadObject(lib);
        return false;
    }
    code.game_code = info->game_code ? info->game_code : "";
    rom_sha1 = info->rom_sha1 ? info->rom_sha1 : "";
    code.functions = info->functions;
    code.function_count = info->function_count;
    code.overlays = info->overlays;
    code.overlay_count = info->overlay_count;
    code.arm7_functions = info->arm7_functions;
    code.arm7_function_count = info->arm7_function_count;
    code.arm7_sha1 = info->arm7_sha1 ? info->arm7_sha1 : "";
    code.arm7_note = info->arm7_note ? info->arm7_note : "";
    read_module_ahead(reinterpret_cast<const void*>(load));
    return true;  // (never unloaded: the game's code runs until exit)
}

}  // namespace ntr
