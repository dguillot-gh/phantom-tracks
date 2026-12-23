// Where the OpenGL renderer's texture cache gets replacement pictures for the game's 3D textures (GPU3D_Texcache.h,
// patched in third_party/CMakeLists.txt). Implemented by ntr::TexturePack; all of it is called on the render thread.
#pragma once

#include <cstdint>
#include <vector>

namespace ntr {

// Texels as melonDS decodes them (RGB6A5: 4 bytes a texel, red, green and blue 0-63, alpha 0-31). levels[0] is
// `width` x `height`, each next one half of it (at least 1), down to 1 x 1.
struct TexturePicture {
    uint32_t width = 0, height = 0;
    std::vector<std::vector<uint8_t>> levels;
};

class TextureSource {
public:
    virtual ~TextureSource() = default;

    // The replacement for a texture just decoded. `changing`: its place in VRAM keeps getting new pictures (animated).
    // Null: none, or none yet; then `waiting` is not 0 when one is being read, and arrived(waiting) says when to ask
    // again. The picture is good until the next call.
    virtual const TexturePicture* get(const uint8_t* rgb6a5, uint32_t width, uint32_t height, bool changing,
                                      uint64_t& waiting) = 0;
    // Once a frame, before the textures are used. True: pictures came since the last call (arrived() says which).
    virtual bool poll() = 0;
    virtual bool arrived(uint64_t waiting) const = 0;
};

}  // namespace ntr
