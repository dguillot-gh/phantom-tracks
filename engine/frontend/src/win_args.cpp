// The Windows command line as UTF-8. In every Windows build of the games and the launcher (win_pick.cpp is only in those
// that pick a ROM).
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include "win_args.hpp"

#include <utility>

namespace ntr {

std::vector<std::string> win_utf8_args(int argc, char** argv) {
    int count = 0;
    wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!wide) return {argv, argv + argc};
    std::vector<std::string> args;
    for (int i = 0; i < count; ++i) {
        const int size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr);
        std::string arg(size, '\0');
        if (size) {
            WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, arg.data(), size, nullptr, nullptr);
            arg.pop_back();
        }
        args.push_back(std::move(arg));
    }
    LocalFree(wide);
    return args;
}

}  // namespace ntr
#endif
