// "Report a bug" on the PC (bug_report.hpp).
#include "bug_report.hpp"
#include "ntr/log_redaction.hpp"

#include <SDL3/SDL.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <sstream>

#include "cpu_info.hpp"
#include "log_file.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__APPLE__)
#include "mac_platform.hpp"
#else
#include <sys/utsname.h>
#endif

#include "game_info.hpp"  // (NTR_GAME_TITLE, NTR_GAME_SHORT, NTR_REPORT_REPO)
#ifndef NTR_BUILD_LABEL
#define NTR_BUILD_LABEL "(unknown version)"
#endif

namespace fs = std::filesystem;

namespace ntr {
namespace {

std::string read_text(const fs::path& p, size_t max_bytes) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (s.size() > max_bytes) s = "[...]\n" + s.substr(s.size() - max_bytes);
    return s;
}

std::string os_name() {
#ifdef _WIN32
    // (GetVersionEx says 8 to a program without a manifest; ntdll's RtlGetVersion tells the truth)
    struct Ver {
        ULONG size, major, minor, build, platform;
        WCHAR sp[128];
    } v{sizeof(Ver), 0, 0, 0, 0, {}};
    if (HMODULE nt = GetModuleHandleW(L"ntdll.dll"))
        if (auto get = reinterpret_cast<LONG(WINAPI*)(Ver*)>(reinterpret_cast<void*>(GetProcAddress(nt, "RtlGetVersion"))))
            get(&v);
    char text[96];
    std::snprintf(text, sizeof text, "Windows %lu.%lu build %lu", v.major, v.minor, v.build);
    return text;
#elif defined(__APPLE__)
    return ntr::mac_os_version();
#else
    utsname u{};
    if (uname(&u) != 0) return SDL_GetPlatform();
    return std::string(u.sysname) + " " + u.release + " " + u.machine;
#endif
}

// The player's home folder in the text, as ~ (their user name is in it).
std::string scrub(std::string s) {
#ifdef _WIN32
    const char* home = std::getenv("USERPROFILE");
#else
    const char* home = std::getenv("HOME");
#endif
    if (home && std::strlen(home) >= 4) {
        for (const std::string& h : {std::string(home), fs::path(home).generic_string()})
            for (size_t at = s.find(h); at != std::string::npos; at = s.find(h, at + 1)) s.replace(at, h.size(), "~");
    }
    std::string out;
    out.reserve(s.size());
    size_t pos = 0;
    while (pos < s.size()) {
        const size_t nl = s.find('\n', pos);
        const size_t end = nl == std::string::npos ? s.size() : nl + 1;
        out += ntr::redact_log_line(s.substr(pos, end - pos));
        pos = end;
    }
    return out;
}

std::string first_line(const std::string& s) { return s.substr(0, s.find_first_of("\r\n")); }

std::string url_encode(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += char(c);
        } else {
            char hex[4];
            std::snprintf(hex, sizeof hex, "%%%02X", c);
            out += hex;
        }
    }
    return out;
}

std::string now_text(const char* format) {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    char text[40];
    std::strftime(text, sizeof text, format, &tm);
    return text;
}

void section(std::ostringstream& out, const std::string& name, const std::string& text) {
    out << "\n==== " << name << " ====\n" << (text.empty() ? "(none)\n" : text);
    if (!text.empty() && text.back() != '\n') out << '\n';
}

}  // namespace

fs::path write_bug_report(const BugReportInfo& info, std::string& error) {
    std::error_code ec;
    const fs::path& d = info.data_dir;
    std::ostringstream out;
    out << NTR_GAME_TITLE " Recomp bug report\n";
    out << "Written:  " << now_text("%Y-%m-%d %H:%M:%S") << "\n";
    out << "App:      " NTR_BUILD_LABEL "\n";
    out << "ROM:      " << info.rom_code << " " << info.rom_release << ", SHA-1 " << info.rom_sha1 << "\n";
    out << "System:   " << os_name() << ", " << SDL_GetNumLogicalCPUCores() << " CPU threads, " << SDL_GetSystemRAM()
        << " MB RAM\n";
    const std::string cpu = ntr::cpu_model();
    out << "CPU:      " << (cpu.empty() ? "(not known)" : cpu) << "\n";
    const char* video = SDL_GetCurrentVideoDriver();
    out << "Display:  " << (video ? video : "?");
    if (const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay()))
        out << ", " << m->w << "x" << m->h << " @ " << m->refresh_rate << " Hz";
    out << "\n";
    out << "GPU:      " << first_line(read_text(d / "gpu.txt", 400)) << "  (OpenGL version, renderer)\n";
    {  // every controller SDL sees (one PlayStation controller listed twice: a virtual copy from Steam or DS4Windows)
        int n = 0;
        SDL_JoystickID* ids = SDL_GetGamepads(&n);
        out << "Pads:     ";
        for (int i = 0; i < n; i++) {
            const char* name = SDL_GetGamepadNameForID(ids[i]);
            char vp[32];
            std::snprintf(vp, sizeof vp, " (%04x:%04x)", unsigned(SDL_GetGamepadVendorForID(ids[i])),
                          unsigned(SDL_GetGamepadProductForID(ids[i])));
            out << (i ? "; " : "") << (name ? name : "?") << vp;
        }
        out << (n ? "" : "none") << "\n";
        SDL_free(ids);
    }
    out << "Renderer: " << info.renderer << "\n";
    // (portable.txt beside the program: a game's own data\ is d; the launcher's data\games\<id> is three up)
    const bool portable = fs::exists(d.parent_path() / "portable.txt", ec) ||
                          fs::exists(d.parent_path().parent_path().parent_path() / "portable.txt", ec);
    out << "Data:     " << (portable ? "portable (data\\ beside the program)" : "per user") << "\n";
    if (fs::exists(d / "game" / (NTR_GAME_SHORT "_game.dll"), ec))
        out << "Game:     game/" NTR_GAME_SHORT "_game.dll, " << (fs::file_size(d / "game" / (NTR_GAME_SHORT "_game.dll"), ec) >> 10)
            << " KB, built by the exe with SHA-1 " << first_line(read_text(d / "game" / (NTR_GAME_SHORT "_game.id"), 100)) << "\n";
    else if (fs::exists(d / "game" / ("lib" NTR_GAME_SHORT "_game.dylib"), ec))
        out << "Game:     game/lib" NTR_GAME_SHORT "_game.dylib, "
            << (fs::file_size(d / "game" / ("lib" NTR_GAME_SHORT "_game.dylib"), ec) >> 10)
            << " KB, built by the app with SHA-1 " << first_line(read_text(d / "game" / (NTR_GAME_SHORT "_game.id"), 100)) << "\n";
    else if (fs::exists(d / "game" / ("lib" NTR_GAME_SHORT "_game.so"), ec))
        out << "Game:     game/lib" NTR_GAME_SHORT "_game.so, "
            << (fs::file_size(d / "game" / ("lib" NTR_GAME_SHORT "_game.so"), ec) >> 10)
            << " KB, built by the program with SHA-1 " << first_line(read_text(d / "game" / (NTR_GAME_SHORT "_game.id"), 100)) << "\n";
    section(out, "settings.ini", read_text(d / "settings.ini", 16 * 1024));
    section(out, "perf.txt (frame timing, one line a second, the last two minutes of play)", read_text(d / "perf.txt", 40 * 1024));
    section(out, "opt-build.log (the game build)", read_text(d / "opt-build.log", 24 * 1024));
    section(out, "link.log", read_text(d / "opt" / "link.log", 8 * 1024));
    section(out, "log.txt (the end)", log::tail(96 * 1024));

    fs::create_directories(d, ec);
    const fs::path path = d / ("bug-report-" + now_text("%Y%m%d-%H%M%S") + ".txt");
    std::ofstream f(path, std::ios::binary);
    f << scrub(out.str());
    if (!f.flush()) {
        error = "Cannot write " + scrub(path.string());
        return {};
    }
    std::fprintf(stderr, "bug report: %s\n", path.filename().string().c_str());
    return path;
}

bool open_bug_report(const fs::path& report, const BugReportInfo& info, std::string& error) {
    std::error_code ec;
#ifdef __APPLE__
    ntr::mac_reveal_file(fs::absolute(report, ec).string());
#else
    const auto u8 = fs::absolute(info.data_dir, ec).generic_u8string();
    const std::string u8_str(u8.begin(), u8.end());
    const std::string folder = (!u8_str.empty() && u8_str[0] == '/') ? "file://" + u8_str : "file:///" + u8_str;
    if (!SDL_OpenURL(folder.c_str())) error = "Cannot open the data folder: " + std::string(SDL_GetError());
#endif

    // The repo's bug form (.github/ISSUE_TEMPLATE/bug_report.yml), its fields filled in by their ids. A short summary
    // only (the file has the rest): a long URL is refused. A dropdown given an option it doesn't have stays unpicked.
    const std::string gpu = first_line(read_text(info.data_dir / "gpu.txt", 400)).substr(0, 100);
    const std::string code = info.rom_code;
    const char* game = code.rfind("AZE", 0) == 0 ? "Phantom Hourglass" : code.rfind("BKI", 0) == 0 ? "Spirit Tracks" : "";
    const char region = code.size() == 4 ? code[3] : '?';
    const char* region_name = region == 'E' ? "USA" : region == 'P' ? "Europe" : region == 'J' ? "Japan" : "";
#ifdef _WIN32
    const char* platform = "Windows";
#elif defined(__APPLE__)
    const char* platform = "macOS";
#else
    const char* platform = "Linux";
#endif
    const std::string files = "**Please attach " + report.filename().string() +
                              "** (drag it here from the folder that just opened).\n\n---\nApp " NTR_BUILD_LABEL ", ROM " +
                              code + ", " + os_name() + ", " + gpu + ", " + info.renderer;
    std::string url = "https://github.com/" NTR_REPORT_REPO "/issues/new?template=bug_report.yml&title=" +
                      url_encode("Bug: ") + "&version=" + url_encode(NTR_BUILD_LABEL) + "&platform=" + platform +
                      "&files=" + url_encode(files);
    if (*game) url += "&game=" + url_encode(game);
    if (*region_name) url += "&region=" + url_encode(region_name);
    if (!SDL_OpenURL(url.c_str())) {
        error = "Cannot open the browser: " + std::string(SDL_GetError());
        return false;
    }
    return error.empty();
}

}  // namespace ntr
