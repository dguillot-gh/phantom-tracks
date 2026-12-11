// The renderer setting (settings.ini's "renderer", the launcher's Renderer row, --renderer) for both games.
// The menus offer Software and OpenGL. Compute (melonDS's compute-shader renderer) is for developers only, with
// --renderer compute for one run: a saved "compute" (the old default) is read as OpenGL.
#pragma once

#include <string>

namespace ntr::renderer_choice {

struct Choice {
    bool gpu = true;       // a GL renderer, else the software one
    bool compute = false;  // with gpu: the compute renderer (only from --renderer compute)
};

// settings.ini / the launcher: "software", else OpenGL ("gpu", "opengl" and the retired "compute").
inline Choice from_setting(const std::string& v) {
    return {v != "software", false};
}

// --renderer for one run: "software", "gpu" / "opengl", or "compute" (developers). Anything else: `current`.
inline Choice from_arg(const std::string& v, Choice current) {
    if (v == "software") return {false, false};
    if (v == "gpu" || v == "opengl") return {true, false};
    if (v == "compute") return {true, true};
    return current;
}

// What a game writes back to settings.ini: never "compute", so a developer's run does not change the next launch.
// `opengl` is the game's spelling of the OpenGL renderer ("gpu" in Phantom Hourglass, "opengl" in Spirit Tracks).
inline const char* to_setting(const Choice& c, const char* opengl) { return c.gpu ? opengl : "software"; }

// The note shown once when the renderer asked for could not start (the game then remembers the fallback).
inline const char* fallback_note(bool compute_to_opengl) {
    return compute_to_opengl ? "Compute could not start: using OpenGL" : "OpenGL could not start: using Software";
}

}  // namespace ntr::renderer_choice
