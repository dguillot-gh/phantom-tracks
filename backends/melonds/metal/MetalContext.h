// Shared Apple Metal device, command queue, texture handle registry, and shader compilation helpers.
// Used by backends/melonds/metal/ (2D/3D DS renderers), engine/runtime/src/mtl_*.mm, and mtl_present.mm.
#pragma once

#ifdef __OBJC__
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#endif

#include <cstdint>
#include <string>

namespace ntr::mtl {

// Initializes the default system Metal device and command queue (idempotent).
bool init(std::string& error);
void shutdown();

bool available();
std::string device_name();

// 1-based handle registry mapping `unsigned` (stored in ntr::Frame::gl_texture, layer[k].texture, etc.)
// to ARC-retained id<MTLTexture> instances. Handle 0 always represents null.
#ifdef __OBJC__
id<MTLDevice> device();
id<MTLCommandQueue> command_queue();

// Returns the active command buffer (creating one if needed) for batched encoding on the game thread.
id<MTLCommandBuffer> command_buffer();
// Commits the active command buffer (without waiting). Safe to call when none is active.
void commit();
// Commits the active command buffer and blocks until the GPU finishes executing it.
void commit_and_wait();

unsigned register_texture(id<MTLTexture> tex);
void replace_texture(unsigned handle, id<MTLTexture> tex);
id<MTLTexture> lookup_texture(unsigned handle);
void release_texture(unsigned handle);

// Compiles Metal Shading Language source at runtime using macOS's built-in compiler (no Xcode dependency).
id<MTLLibrary> compile_library(const char* source, const char* label, std::string& error);

// Convenience: allocates a 2D or 2DArray texture with standard settings.
id<MTLTexture> make_texture_2d(int w, int h, MTLPixelFormat fmt, MTLTextureUsage usage,
                               MTLStorageMode storage = MTLStorageModePrivate);
id<MTLTexture> make_texture_array(int w, int h, int layers, MTLPixelFormat fmt, MTLTextureUsage usage,
                                  MTLStorageMode storage = MTLStorageModePrivate);

// CPU-uploadable textures: Shared on unified memory, Private + staging blit on discrete GPUs.
id<MTLTexture> make_upload_texture_2d(int w, int h, MTLPixelFormat fmt,
                                      MTLTextureUsage usage = MTLTextureUsageShaderRead);
id<MTLTexture> make_upload_texture_array(int w, int h, int layers, MTLPixelFormat fmt,
                                         MTLTextureUsage usage = MTLTextureUsageShaderRead);
void upload_texture_2d(id<MTLTexture> tex, int x, int y, int w, int h,
                       const void* bytes, size_t bytes_per_row);
void upload_texture_slice(id<MTLTexture> tex, int slice, int x, int y, int w, int h,
                          const void* bytes, size_t bytes_per_row);

// Creates a simple single-color-target render pipeline with no depth attachment or vertex descriptor.
id<MTLRenderPipelineState> make_pipeline(id<MTLLibrary> lib, const char* vs_name, const char* fs_name,
                                         MTLPixelFormat color_fmt, bool blend, std::string& error);

// 256-byte-aligned transient GPU memory valid until the active command buffer completes.
struct TransientSlice {
    id<MTLBuffer> buffer = nil;
    NSUInteger offset = 0;
};
TransientSlice alloc_transient(const void* data, size_t bytes);
#else
void commit();
void commit_and_wait();
void release_texture(unsigned handle);
#endif

// Queries dimensions of a registered texture handle (returns false if invalid).
bool texture_size(unsigned handle, int& w, int& h);

}  // namespace ntr::mtl
