// The scene as the real-time lighting needs it: every polygon the game sends the 3D geometry engine, before the engine
// culls and clips it (what stands just outside the picture still casts its shadow into it), with the camera and the
// projection it was drawn with. Filled in our patched GPU3D.cpp (third_party/CMakeLists.txt), read by
// runtime/src/gl_lighting.cpp. Off (nothing kept, one test per polygon) until FfccLightCapture is set.
//
// A scene can be built while another one is shown, and the frame interpolation (runtime/src/gx_stream.cpp) builds blended
// ones in between and puts the real one back. So each stored polygon carries the number of the scene it belongs to in
// three bits of its attributes the DS does not use (8-10), which move and come back with it: the picture's own polygons
// say which scene is theirs.
#pragma once

#include <cstdint>
#include <vector>

namespace melonDS {

struct FfccLightPoly {
    int32_t pos[4][3];    // clip space x, y, w (20.12)
    int16_t tex[4][2];    // texture coordinates (12.4)
    uint32_t attr, texparam, texpal;
    uint8_t color[3];     // the first corner's colour, 0-31
    uint8_t n;            // corners: 3 or 4
};

struct FfccLightScene {
    bool camera_ok = false, projection_ok = false;
    int32_t camera[16] = {};      // the first whole matrix loaded in a position mode (rows, 20.12): world to view
    int32_t projection[16] = {};  // of the first polygon drawn in perspective; polygons with another are not kept
    uint32_t viewport[6] = {};    // (as the geometry engine keeps it: x0, y0, x1, y1, width, height)
    int32_t squeeze = 0;          // x was multiplied by 256 / (256 + 2 * squeeze) (widescreen)
    uint32_t serial = 0;          // another number for each scene built
    std::vector<FfccLightPoly> polys;
    void begin(uint32_t s) {
        camera_ok = projection_ok = false;
        serial = s;
        polys.clear();
    }
};

inline constexpr int kLightReal = 3, kLightReplayed = 2;  // scenes kept: the game's, and the interpolation's
extern bool FfccLightCapture;
extern FfccLightScene FfccLightScenes[kLightReal + kLightReplayed];

inline constexpr uint32_t kLightAttrMask = 0x700;  // bits 8-10 of a stored polygon's attributes: its scene's place + 1
inline int light_scene_of(uint32_t attr) { return int((attr & kLightAttrMask) >> 8) - 1; }

// The texture (a GL_TEXTURE_2D_ARRAY of RGBA8UI, alpha 0-31, and the layer in it) a polygon was drawn with. Only during
// the FfccPost3DHook of the OpenGL renderer.
extern bool (*FfccLightTexture)(void* renderer, uint32_t texparam, uint32_t texpal, unsigned* texture, uint32_t* layer);
extern void* FfccLightRenderer;
extern unsigned FfccLightAttrTex;  // AttrBufferTex: .b = fog flag, .a = stencil-tested shadow volume alpha

}  // namespace melonDS
