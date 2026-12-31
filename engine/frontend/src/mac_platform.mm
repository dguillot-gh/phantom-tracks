#import <Cocoa/Cocoa.h>
#import <Foundation/Foundation.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <mach-o/dyld.h>

#include <SDL3/SDL.h>

#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "mac_platform.hpp"

namespace fs = std::filesystem;

namespace ntr {
namespace {

std::string pick_with_panel(NSString* title, NSArray<NSString*>* exts, std::string& error) {
    error.clear();
    @autoreleasepool {
        NSOpenPanel* panel = [NSOpenPanel openPanel];
        panel.title = title;
        panel.canChooseFiles = YES;
        panel.canChooseDirectories = NO;
        panel.allowsMultipleSelection = NO;
        panel.resolvesAliases = YES;
        NSMutableArray<UTType*>* types = [NSMutableArray arrayWithCapacity:exts.count];
        for (NSString* ext in exts) {
            UTType* t = [UTType typeWithFilenameExtension:ext];
            if (t) [types addObject:t];
        }
        if (types.count > 0) panel.allowedContentTypes = types;
        if ([panel runModal] != NSModalResponseOK) return "";
        NSURL* url = panel.URL;
        if (!url || !url.fileURL) return "";
        const char* fs_path = url.fileSystemRepresentation;
        return fs_path ? std::string(fs_path) : std::string();
    }
}

fs::path utf8_path(std::string_view s) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string_view(reinterpret_cast<const char8_t*>(s.data()), s.size()));
#else
    return fs::u8path(s);
#endif
}

std::string u8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

}  // namespace

std::string mac_pick_rom(std::string& error) {
    return pick_with_panel(@"Select Nintendo DS ROM", @[ @"nds" ], error);
}

std::string mac_pick_zip(std::string& error) {
    return pick_with_panel(@"Select a save pack (.zip)", @[ @"zip" ], error);
}

std::string mac_pick_picture(std::string& error) {
    return pick_with_panel(@"Choose a picture for the launcher background", @[ @"png", @"jpg", @"jpeg" ], error);
}

std::string mac_exe_path() {
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    if (size == 0) return {};
    std::string buf(size, '\0');
    if (_NSGetExecutablePath(buf.data(), &size) != 0) return {};
    buf.resize(std::strlen(buf.c_str()));
    std::error_code ec;
    const fs::path p = fs::weakly_canonical(utf8_path(buf), ec);
    return ec ? buf : u8(p);
}

void mac_open_folder(const std::string& path) {
    @autoreleasepool {
        NSString* ns_path = [NSString stringWithUTF8String:path.c_str()];
        if (!ns_path) return;
        NSURL* url = [NSURL fileURLWithPath:ns_path isDirectory:YES];
        [[NSWorkspace sharedWorkspace] openURL:url];
    }
}

void mac_reveal_file(const std::string& path) {
    @autoreleasepool {
        NSString* ns_path = [NSString stringWithUTF8String:path.c_str()];
        if (!ns_path) return;
        NSURL* url = [NSURL fileURLWithPath:ns_path];
        [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[ url ]];
    }
}

bool mac_reduce_motion() {
    @autoreleasepool {
        return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion] == YES;
    }
}

std::string mac_os_version() {
    @autoreleasepool {
        NSString* v = [[NSProcessInfo processInfo] operatingSystemVersionString];
        return v ? std::string("macOS ") + v.UTF8String : std::string("macOS");
    }
}

bool mac_relaunch_self(const std::string& exe_path) {
    if (exe_path.empty()) return false;
    const fs::path exe = utf8_path(exe_path);
    const fs::path macos_dir = exe.parent_path();
    if (macos_dir.filename() == "MacOS" && macos_dir.parent_path().filename() == "Contents") {
        const fs::path bundle = macos_dir.parent_path().parent_path();
        if (bundle.extension() == ".app") {
            const std::string bundle_s = u8(bundle);
            const char* argv[] = {"/usr/bin/open", "-n", bundle_s.c_str(), nullptr};
            SDL_Process* p = SDL_CreateProcess(argv, false);
            if (!p) return false;
            SDL_DestroyProcess(p);
            return true;
        }
    }
    const char* argv[] = {exe_path.c_str(), nullptr};
    SDL_Process* p = SDL_CreateProcess(argv, false);
    if (!p) return false;
    SDL_DestroyProcess(p);
    return true;
}

}  // namespace ntr
