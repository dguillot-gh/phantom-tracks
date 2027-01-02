#import "MetalContext.h"

#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

namespace ntr::mtl {
namespace {

constexpr size_t kTransientPageSize = 4u * 1024u * 1024u;
constexpr size_t kTransientAlign = 256u;
constexpr size_t kMaxFreePages = 16u;

struct State {
    id<MTLDevice> device = nil;
    id<MTLCommandQueue> queue = nil;
    id<MTLCommandBuffer> cmd = nil;
    std::string name;
    std::mutex reg_mutex;
    std::vector<id<MTLTexture>> textures;  // index = handle - 1
    std::vector<unsigned> free_slots;
    std::mutex pool_mutex;
    std::vector<id<MTLBuffer>> free_pages;
    std::vector<id<MTLBuffer>> used_pages;
    id<MTLBuffer> cur_page = nil;
    size_t cur_off = 0;
};

State& state() {
    static State s;
    return s;
}

}  // namespace

bool init(std::string& error) {
    State& s = state();
    if (s.device && s.queue) return true;
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) {
            error = "No Metal-compatible GPU found on this Mac.";
            return false;
        }
        id<MTLCommandQueue> q = [dev newCommandQueue];
        if (!q) {
            error = "Cannot create Metal command queue.";
            return false;
        }
        s.device = dev;
        s.queue = q;
        s.name = dev.name ? std::string(dev.name.UTF8String) : "Metal GPU";
    }
    return true;
}

void shutdown() {
    State& s = state();
    commit_and_wait();
    {
        std::lock_guard<std::mutex> lock(s.pool_mutex);
        s.cur_page = nil;
        s.cur_off = 0;
        s.used_pages.clear();
        s.free_pages.clear();
    }
    std::lock_guard<std::mutex> lock(s.reg_mutex);
    s.textures.clear();
    s.free_slots.clear();
    s.queue = nil;
    s.device = nil;
    s.name.clear();
}

bool available() {
    State& s = state();
    return s.device != nil && s.queue != nil;
}

std::string device_name() {
    return state().name;
}

id<MTLDevice> device() { return state().device; }
id<MTLCommandQueue> command_queue() { return state().queue; }

id<MTLCommandBuffer> command_buffer() {
    State& s = state();
    if (!s.queue) return nil;
    if (!s.cmd) {
        s.cmd = [s.queue commandBuffer];
        s.cmd.label = @"PhantomTracks";
    }
    return s.cmd;
}

namespace {

void recycle_pages_on_complete(State& s, id<MTLCommandBuffer> buf) {
    std::vector<id<MTLBuffer>> done_pages;
    {
        std::lock_guard<std::mutex> lock(s.pool_mutex);
        done_pages.swap(s.used_pages);
        s.cur_page = nil;
        s.cur_off = 0;
    }
    if (done_pages.empty()) return;
    auto pages = std::make_shared<std::vector<id<MTLBuffer>>>(std::move(done_pages));
    [buf addCompletedHandler:^(id<MTLCommandBuffer>) {
        State& st = state();
        std::lock_guard<std::mutex> lock(st.pool_mutex);
        for (id<MTLBuffer> p : *pages) {
            if (st.free_pages.size() < kMaxFreePages) st.free_pages.push_back(p);
        }
    }];
}

}  // namespace

void commit() {
    State& s = state();
    if (!s.cmd) return;
    id<MTLCommandBuffer> buf = s.cmd;
    s.cmd = nil;
    recycle_pages_on_complete(s, buf);
    [buf commit];
}

void commit_and_wait() {
    State& s = state();
    if (!s.cmd) return;
    id<MTLCommandBuffer> buf = s.cmd;
    s.cmd = nil;
    recycle_pages_on_complete(s, buf);
    [buf commit];
    [buf waitUntilCompleted];
}

unsigned register_texture(id<MTLTexture> tex) {
    if (!tex) return 0;
    State& s = state();
    std::lock_guard<std::mutex> lock(s.reg_mutex);
    if (!s.free_slots.empty()) {
        const unsigned h = s.free_slots.back();
        s.free_slots.pop_back();
        s.textures[size_t(h - 1)] = tex;
        return h;
    }
    s.textures.push_back(tex);
    return unsigned(s.textures.size());
}

void replace_texture(unsigned handle, id<MTLTexture> tex) {
    if (handle == 0) return;
    State& s = state();
    std::lock_guard<std::mutex> lock(s.reg_mutex);
    if (handle <= s.textures.size()) s.textures[size_t(handle - 1)] = tex;
}

id<MTLTexture> lookup_texture(unsigned handle) {
    if (handle == 0) return nil;
    State& s = state();
    std::lock_guard<std::mutex> lock(s.reg_mutex);
    if (handle <= s.textures.size()) return s.textures[size_t(handle - 1)];
    return nil;
}

void release_texture(unsigned handle) {
    if (handle == 0) return;
    State& s = state();
    std::lock_guard<std::mutex> lock(s.reg_mutex);
    if (handle <= s.textures.size() && s.textures[size_t(handle - 1)] != nil) {
        s.textures[size_t(handle - 1)] = nil;
        s.free_slots.push_back(handle);
    }
}

bool texture_size(unsigned handle, int& w, int& h) {
    id<MTLTexture> tex = lookup_texture(handle);
    if (!tex) {
        w = h = 0;
        return false;
    }
    w = int(tex.width);
    h = int(tex.height);
    return true;
}

id<MTLLibrary> compile_library(const char* source, const char* label, std::string& error) {
    State& s = state();
    if (!s.device) {
        error = "Metal device not initialized";
        return nil;
    }
    @autoreleasepool {
        NSString* src = [NSString stringWithUTF8String:source];
        if (!src) {
            error = "Invalid UTF-8 in Metal shader source";
            return nil;
        }
        MTLCompileOptions* opts = [[MTLCompileOptions alloc] init];
        if (@available(macOS 12.0, *)) {
            opts.languageVersion = MTLLanguageVersion2_4;
        }
        NSError* err = nil;
        id<MTLLibrary> lib = [s.device newLibraryWithSource:src options:opts error:&err];
        if (!lib) {
            const char* desc = err ? err.localizedDescription.UTF8String : "unknown error";
            error = std::string(label ? label : "MSL") + " compile failed: " + (desc ? desc : "unknown");
            return nil;
        }
        if (label) lib.label = [NSString stringWithUTF8String:label];
        return lib;
    }
}

id<MTLTexture> make_texture_2d(int w, int h, MTLPixelFormat fmt, MTLTextureUsage usage, MTLStorageMode storage) {
    State& s = state();
    if (!s.device || w <= 0 || h <= 0) return nil;
    MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt
                                                                                 width:NSUInteger(w)
                                                                                height:NSUInteger(h)
                                                                             mipmapped:NO];
    d.usage = usage;
    d.storageMode = storage;
    return [s.device newTextureWithDescriptor:d];
}

id<MTLTexture> make_texture_array(int w, int h, int layers, MTLPixelFormat fmt, MTLTextureUsage usage,
                                  MTLStorageMode storage) {
    State& s = state();
    if (!s.device || w <= 0 || h <= 0 || layers <= 0) return nil;
    MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt
                                                                                 width:NSUInteger(w)
                                                                                height:NSUInteger(h)
                                                                             mipmapped:NO];
    d.textureType = MTLTextureType2DArray;
    d.arrayLength = NSUInteger(layers);
    d.usage = usage;
    d.storageMode = storage;
    return [s.device newTextureWithDescriptor:d];
}

namespace {

MTLStorageMode upload_storage_mode() {
    // Keep uploaded textures private and stage via blit so writes are ordered
    // with the MTLCommandBuffer timeline on both unified and discrete GPUs.
    return MTLStorageModePrivate;
}

void upload_region_blit(id<MTLTexture> tex, int slice, int x, int y, int w, int h,
                        const void* bytes, size_t bytes_per_row) {
    const size_t total = bytes_per_row * size_t(h);
    const TransientSlice staging = alloc_transient(bytes, total);
    id<MTLCommandBuffer> cb = command_buffer();
    if (!staging.buffer || !cb) return;
    id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
    [blit copyFromBuffer:staging.buffer
            sourceOffset:staging.offset
       sourceBytesPerRow:bytes_per_row
     sourceBytesPerImage:total
              sourceSize:MTLSizeMake(NSUInteger(w), NSUInteger(h), 1)
               toTexture:tex
        destinationSlice:NSUInteger(slice)
        destinationLevel:0
       destinationOrigin:MTLOriginMake(NSUInteger(x), NSUInteger(y), 0)];
    [blit endEncoding];
}

}  // namespace

id<MTLTexture> make_upload_texture_2d(int w, int h, MTLPixelFormat fmt, MTLTextureUsage usage) {
    return make_texture_2d(w, h, fmt, usage, upload_storage_mode());
}

id<MTLTexture> make_upload_texture_array(int w, int h, int layers, MTLPixelFormat fmt, MTLTextureUsage usage) {
    return make_texture_array(w, h, layers, fmt, usage, upload_storage_mode());
}

void upload_texture_2d(id<MTLTexture> tex, int x, int y, int w, int h,
                       const void* bytes, size_t bytes_per_row) {
    if (!tex || !bytes || w <= 0 || h <= 0) return;
    if (tex.storageMode == MTLStorageModePrivate) {
        upload_region_blit(tex, 0, x, y, w, h, bytes, bytes_per_row);
        return;
    }
    [tex replaceRegion:MTLRegionMake2D(NSUInteger(x), NSUInteger(y), NSUInteger(w), NSUInteger(h))
           mipmapLevel:0
             withBytes:bytes
           bytesPerRow:bytes_per_row];
}

void upload_texture_slice(id<MTLTexture> tex, int slice, int x, int y, int w, int h,
                          const void* bytes, size_t bytes_per_row) {
    if (!tex || !bytes || w <= 0 || h <= 0 || slice < 0) return;
    if (tex.storageMode == MTLStorageModePrivate) {
        upload_region_blit(tex, slice, x, y, w, h, bytes, bytes_per_row);
        return;
    }
    [tex replaceRegion:MTLRegionMake2D(NSUInteger(x), NSUInteger(y), NSUInteger(w), NSUInteger(h))
           mipmapLevel:0
                 slice:NSUInteger(slice)
             withBytes:bytes
           bytesPerRow:bytes_per_row
         bytesPerImage:0];
}

id<MTLRenderPipelineState> make_pipeline(id<MTLLibrary> lib, const char* vs_name, const char* fs_name,
                                         MTLPixelFormat color_fmt, bool blend, std::string& error) {
    State& s = state();
    if (!s.device || !lib) {
        error = "Metal device or library missing";
        return nil;
    }
    id<MTLFunction> vs = [lib newFunctionWithName:[NSString stringWithUTF8String:vs_name]];
    id<MTLFunction> fs = [lib newFunctionWithName:[NSString stringWithUTF8String:fs_name]];
    if (!vs || !fs) {
        error = std::string("Missing Metal shader entry point: ") + (vs ? fs_name : vs_name);
        return nil;
    }
    MTLRenderPipelineDescriptor* d = [[MTLRenderPipelineDescriptor alloc] init];
    d.vertexFunction = vs;
    d.fragmentFunction = fs;
    MTLRenderPipelineColorAttachmentDescriptor* c = d.colorAttachments[0];
    c.pixelFormat = color_fmt;
    if (blend) {
        c.blendingEnabled = YES;
        c.rgbBlendOperation = MTLBlendOperationAdd;
        c.alphaBlendOperation = MTLBlendOperationAdd;
        c.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        c.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        c.sourceAlphaBlendFactor = MTLBlendFactorOne;
        c.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    }
    NSError* ns_err = nil;
    id<MTLRenderPipelineState> pso = [s.device newRenderPipelineStateWithDescriptor:d error:&ns_err];
    if (!pso) {
        const char* desc = ns_err ? ns_err.localizedDescription.UTF8String : "unknown error";
        error = std::string("Pipeline ") + vs_name + "/" + fs_name + " failed: " + (desc ? desc : "unknown");
    }
    return pso;
}

TransientSlice alloc_transient(const void* data, size_t bytes) {
    State& s = state();
    if (!s.device) return {};
    const size_t copy_bytes = bytes;
    const size_t aligned = ((std::max<size_t>(bytes, 1u)) + (kTransientAlign - 1u)) & ~(kTransientAlign - 1u);
    if (aligned > kTransientPageSize) {
        id<MTLBuffer> big = data && copy_bytes
            ? [s.device newBufferWithBytes:data length:aligned options:MTLResourceStorageModeShared]
            : [s.device newBufferWithLength:aligned options:MTLResourceStorageModeShared];
        if (data && copy_bytes && big && copy_bytes < aligned) {
            std::memset(static_cast<uint8_t*>(big.contents) + copy_bytes, 0, aligned - copy_bytes);
        }
        return {big, 0};
    }

    // Ensure an active command buffer exists so pages are recycled on its completion.
    (void)command_buffer();
    id<MTLBuffer> page = nil;
    size_t offset = 0;
    {
        std::lock_guard<std::mutex> lock(s.pool_mutex);
        if (!s.cur_page || s.cur_off + aligned > kTransientPageSize) {
            if (!s.free_pages.empty()) {
                s.cur_page = s.free_pages.back();
                s.free_pages.pop_back();
            } else {
                s.cur_page = [s.device newBufferWithLength:kTransientPageSize options:MTLResourceStorageModeShared];
            }
            s.cur_off = 0;
            if (s.cur_page) s.used_pages.push_back(s.cur_page);
        }
        page = s.cur_page;
        offset = s.cur_off;
        s.cur_off += aligned;
    }
    if (!page) return {};
    uint8_t* dst = static_cast<uint8_t*>(page.contents) + offset;
    if (data && copy_bytes) std::memcpy(dst, data, copy_bytes);
    else std::memset(dst, 0, aligned);
    return {page, NSUInteger(offset)};
}

}  // namespace ntr::mtl
