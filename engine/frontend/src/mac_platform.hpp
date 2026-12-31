// Native macOS platform helpers (Cocoa/Foundation/AppKit) implemented in mac_platform.mm.
#pragma once

#include <string>

namespace ntr {

// Synchronous NSOpenPanel pickers on the main thread; return "" if cancelled or failed.
std::string mac_pick_rom(std::string& error);
std::string mac_pick_zip(std::string& error);
std::string mac_pick_picture(std::string& error);

// Canonical path to the running Mach-O executable (_NSGetExecutablePath).
std::string mac_exe_path();

// Opens a folder in Finder, or reveals a specific file selected in Finder.
void mac_open_folder(const std::string& path);
void mac_reveal_file(const std::string& path);

// Accessibility "Reduce motion" preference (NSWorkspace).
bool mac_reduce_motion();

// Human-readable OS version string, e.g. "macOS Version 15.2 (Build ...)".
std::string mac_os_version();

// Relaunches the app bundle via /usr/bin/open -n (or the raw executable if not inside a .app).
bool mac_relaunch_self(const std::string& exe_path);

}  // namespace ntr
