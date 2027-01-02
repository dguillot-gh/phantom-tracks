// Native Apple Metal presenter (CAMetalLayer + MSL) implementing GlPresenter when NTR_METAL=ON.
// Uses MTLPixelFormatBGRA8Unorm uniformly so CPU 0xAARRGGBB buffers match GPU textures with zero swizzling.
#include "mtl_present_impl.hpp"

namespace ntr {

namespace {
constexpr const char* kMetalViewProp = "ntr.metal_view";
}  // namespace

void attach_metal_view(SDL_Window* window) {
    if (!window) return;
    SDL_PropertiesID props = SDL_GetWindowProperties(window);
    if (SDL_GetPointerProperty(props, kMetalViewProp, nullptr)) return;
    if (SDL_MetalView v = SDL_Metal_CreateView(window)) {
        SDL_SetPointerProperty(props, kMetalViewProp, v);
    }
}

void detach_metal_view(SDL_Window* window) {
    if (!window) return;
    SDL_PropertiesID props = SDL_GetWindowProperties(window);
    if (SDL_MetalView v = static_cast<SDL_MetalView>(SDL_GetPointerProperty(props, kMetalViewProp, nullptr))) {
        SDL_SetPointerProperty(props, kMetalViewProp, nullptr);
        SDL_Metal_DestroyView(v);
    }
}

GlPresenter::GlPresenter() : mtl_(std::make_unique<MetalImpl>()) {}
GlPresenter::~GlPresenter() { shutdown(); }

bool GlPresenter::init(SDL_Window* window, std::string& error) {
    window_ = window;
    if (!mtl_) mtl_ = std::make_unique<MetalImpl>();
    if (!mtl::init(error)) return false;

    @autoreleasepool {
        id<MTLDevice> dev = mtl::device();
        SDL_MetalView existing = static_cast<SDL_MetalView>(
            SDL_GetPointerProperty(SDL_GetWindowProperties(window), kMetalViewProp, nullptr));
        if (existing) {
            mtl_->view = existing;
            mtl_->owns_view = false;
        } else {
            mtl_->view = SDL_Metal_CreateView(window);
            mtl_->owns_view = (mtl_->view != nullptr);
        }
        if (!mtl_->view) {
            error = std::string("SDL_Metal_CreateView failed: ") + SDL_GetError();
            return false;
        }
        mtl_->layer = (__bridge CAMetalLayer*)SDL_Metal_GetLayer(mtl_->view);
        if (!mtl_->layer) {
            error = "Cannot obtain CAMetalLayer from SDL window.";
            return false;
        }
        mtl_->layer.device = dev;
        mtl_->layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
        mtl_->layer.framebufferOnly = NO;  // required for read_window()
        mtl_->layer.displaySyncEnabled = NO;

        id<MTLLibrary> lib = mtl::compile_library(mtl_shaders::kPresentMsl, "MetalPresenter", error);
        if (!lib) return false;

        mtl_->pipe_blend = make_pipe(dev, lib, @"present_vs", @"present_fs", MTLPixelFormatBGRA8Unorm, true, true, error);
        mtl_->pipe_opaque = make_pipe(dev, lib, @"present_vs", @"present_fs", MTLPixelFormatBGRA8Unorm, false, true, error);
        mtl_->pipe_filter = make_pipe(dev, lib, @"filter_vs", @"filter_fs", MTLPixelFormatBGRA8Unorm, true, true, error);
        mtl_->pipe_easu = make_pipe(dev, lib, @"easu_vs", @"easu_fs", MTLPixelFormatBGRA8Unorm, false, false, error);
        mtl_->pipe_rcas = make_pipe(dev, lib, @"rcas_vs", @"rcas_fs", MTLPixelFormatBGRA8Unorm, true, true, error);
        mtl_->pipe_gsr = make_pipe(dev, lib, @"gsr_vs", @"gsr_fs", MTLPixelFormatBGRA8Unorm, true, true, error);
        if (!mtl_->pipe_blend || !mtl_->pipe_opaque || !mtl_->pipe_filter || !mtl_->pipe_easu || !mtl_->pipe_rcas ||
            !mtl_->pipe_gsr) {
            if (error.empty()) error = "Failed to build Metal presenter pipelines.";
            return false;
        }

        mtl_->smp_nearest = make_sampler(dev, MTLSamplerMinMagFilterNearest);
        mtl_->smp_linear = make_sampler(dev, MTLSamplerMinMagFilterLinear);
        for (int i = 0; i < MetalImpl::kRingCount; i++) {
            mtl_->vbuf[i] = [dev newBufferWithLength:MetalImpl::kMaxVerts * 4 * sizeof(float)
                                             options:MTLResourceStorageModeShared];
            mtl_->soft_tex[i] = mtl::make_texture_array(256, 192, 2, MTLPixelFormatBGRA8Unorm,
                                                        MTLTextureUsageShaderRead, MTLStorageModeShared);
        }
        mtl_->frame_sem = dispatch_semaphore_create(MetalImpl::kRingCount);
        mtl_->frame_in_flight = false;

        mtl_->dummy_array = mtl::make_texture_array(1, 1, 2, MTLPixelFormatBGRA8Unorm, MTLTextureUsageShaderRead,
                                                    MTLStorageModeShared);
        mtl_->dummy_2d = mtl::make_texture_2d(1, 1, MTLPixelFormatBGRA8Unorm, MTLTextureUsageShaderRead,
                                              MTLStorageModeShared);
        mtl_->thumb_tex = mtl::make_texture_array(256, 192, kThumbLayers, MTLPixelFormatBGRA8Unorm,
                                                  MTLTextureUsageShaderRead, MTLStorageModeShared);

        // 8x8 ASCII + Extended Latin font atlas (128x128 R8).
        uint8_t atlas[128 * 128] = {};
        for (int c = 0; c < 128; c++) {
            for (int row = 0; row < 8; row++) {
                const uint8_t bits = static_cast<uint8_t>(font8x8_basic[c][row]);
                const int ox = (c % 16) * 8, oy = (c / 16) * 8 + row;
                for (int col = 0; col < 8; col++) atlas[oy * 128 + ox + col] = (bits & (1u << col)) ? 255 : 0;
            }
        }
        for (int c = 0xA0; c < 0x100; c++) {
            for (int row = 0; row < 8; row++) {
                const uint8_t bits = static_cast<uint8_t>(font8x8_ext_latin[c - 0xA0][row]);
                const int ox = (c % 16) * 8, oy = (c / 16) * 8 + row;
                for (int col = 0; col < 8; col++) atlas[oy * 128 + ox + col] = (bits & (1u << col)) ? 255 : 0;
            }
        }
        mtl_->font_tex = mtl::make_texture_2d(128, 128, MTLPixelFormatR8Unorm, MTLTextureUsageShaderRead,
                                              MTLStorageModeShared);
        [mtl_->font_tex replaceRegion:MTLRegionMake2D(0, 0, 128, 128)
                          mipmapLevel:0
                            withBytes:atlas
                          bytesPerRow:128];

        mtl_->reset_uniforms();
        mtl_->cur_tex = mtl_->soft_tex[0];
        mtl_->cur_font = mtl_->font_tex;
        mtl_->cur_image = mtl_->dummy_2d;
        mtl_->cur_tex_smp = mtl_->smp_nearest;
        mtl_->cur_image_smp = mtl_->smp_nearest;

        max_texture_ = 16384;
        version_ = "Metal (" + mtl::device_name() + ")";
        gpu_ok_ = true;
        vsync_asked_ = vsync_ = false;
        lost_ = false;
    }
    return true;
}

void GlPresenter::shutdown() {
    if (!mtl_) return;
    mtl_->end_encoder();
    if (mtl_->cmd) {
        [mtl_->cmd commit];
        [mtl_->cmd waitUntilCompleted];
        mtl_->cmd = nil;
    }
    mtl::commit_and_wait();
    if (mtl_->frame_in_flight && mtl_->frame_sem) {
        mtl_->frame_in_flight = false;
        dispatch_semaphore_signal(mtl_->frame_sem);
    }
    mtl_->frame_sem = nil;
    mtl_->drawable = nil;
    mtl_->target = nil;
    if (mtl_->view && mtl_->owns_view) {
        SDL_Metal_DestroyView(mtl_->view);
    }
    mtl_->view = nullptr;
    mtl_->owns_view = false;
    mtl_->layer = nil;
    mtl_.reset();
    gpu_ok_ = false;
}

void GlPresenter::release() {}
bool GlPresenter::acquire() { return mtl_ && mtl_->layer != nil; }
bool GlPresenter::recover(std::string& error) { return init(window_, error); }
void GlPresenter::lose_for_test(bool) {}

void GlPresenter::set_vsync(bool on) {
    if (on == vsync_asked_ || !mtl_ || !mtl_->layer) return;
    vsync_asked_ = on;
    mtl_->layer.displaySyncEnabled = on ? YES : NO;
    vsync_ = on;
    std::fprintf(stderr, "video: Metal displaySync %s\n", on ? "on" : "off");
}

bool GlPresenter::can_display(const ntr::Frame& frame) const {
    if (!mtl_ || !mtl_->layer || lost_) return false;
    if (frame.gl_texture) return mtl::lookup_texture(frame.gl_texture) != nil;
    return true;
}

void GlPresenter::begin(int width, int height) {
    if (!mtl_ || !mtl_->layer) return;
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    offscreen_ = false;
    shift_ = 0.0f;
    fade_ = 1.0f;
    if (mtl_->frame_sem && !mtl_->frame_in_flight) {
        dispatch_semaphore_wait(mtl_->frame_sem, DISPATCH_TIME_FOREVER);
        mtl_->frame_in_flight = true;
    }
    mtl_->ring_idx = (mtl_->ring_idx + 1) % MetalImpl::kRingCount;
    mtl_->vert_pos = 0;
    mtl_->encoder_dirty = false;
    mtl_->has_scissor = false;
    mtl_->reset_uniforms();
    if (mtl_->drawable_w != width_ || mtl_->drawable_h != height_) {
        mtl_->drawable_w = width_;
        mtl_->drawable_h = height_;
        mtl_->layer.drawableSize = CGSizeMake(width_, height_);
    }

    @autoreleasepool {
        // Flush any pending melonDS/post-FX work encoded on the shared command buffer before presenting.
        mtl::commit();
        mtl_->cmd = [mtl::command_queue() commandBuffer];
        mtl_->cmd.label = @"MetalPresenter";
        mtl_->drawable = [mtl_->layer nextDrawable];
        mtl_->target = mtl_->drawable ? mtl_->drawable.texture : nil;
    }
}

void GlPresenter::ui_layer(float alpha, float dy) {
    fade_ = std::clamp(alpha, 0.0f, 1.0f);
    shift_ = dy;
    if (mtl_) {
        mtl_->u.fade = fade_;
        mtl_->u.shift = shift_;
    }
}

float GlPresenter::screen_bend() { return screen_filter_ == ScreenFilter::CrtPlus && !flat_ ? filter_strength_ : 0.0f; }

void GlPresenter::hold_wide(const ntr::Frame& frame, bool pair, uint64_t tick) {
    if (!mtl_ || !frame.gl_texture || frame.wide_layer < 0 || frame.wide_layer > 1) return;
    id<MTLTexture> src = mtl::lookup_texture(frame.gl_texture);
    if (!src) return;
    const int w = int(src.width), h = int(src.height);
    if (w <= 0 || h <= 0) return;

    // Wait for any in-flight render work on the shared buffer before blitting.
    id<MTLCommandBuffer> cmd = mtl::command_buffer();
    if (!cmd) return;

    if (!tick && changing_) {
        mtl_->next_tex[0] = mtl_->next_tex[1] = nil;
        changing_ = next_touch_ = false;
        next_run_ = 0;
    }
    held_extra_ = std::max(0, frame.wide_extra);
    held_at_[frame.wide_layer] = tick;
    if (waiting_) {
        std::swap(mtl_->held_tex[1], mtl_->wait_tex);
        waiting_ = false;
    }
    bool wait = pair && frame.wide_layer == 1;
    if (!mtl_->held_tex[0] || w != held_w_ || h != held_h_) {
        for (int i = 0; i < 2; i++) {
            mtl_->held_tex[i] = mtl::make_texture_array(w, h, 1, MTLPixelFormatBGRA8Unorm,
                                                        MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget,
                                                        MTLStorageModePrivate);
        }
        mtl_->wait_tex = nil;
        held_w_ = w;
        held_h_ = h;
        wait = false;
    }
    if (wait && !mtl_->wait_tex) {
        mtl_->wait_tex = mtl::make_texture_array(w, h, 1, MTLPixelFormatBGRA8Unorm,
                                                 MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget,
                                                 MTLStorageModePrivate);
    }
    id<MTLTexture> dst = wait ? mtl_->wait_tex : mtl_->held_tex[frame.wide_layer];
    copy_tex_slice(cmd, src, NSUInteger(frame.wide_layer), dst, 0, NSUInteger(w), NSUInteger(h));
    waiting_ = wait;
}

void GlPresenter::keep_ahead(const ntr::Frame& frame, int slot) {
    if (!mtl_ || !frame.gl_texture || slot < 0 || slot >= kAhead || frame.wide_layer < 0 || frame.wide_layer > 1) return;
    id<MTLTexture> src = mtl::lookup_texture(frame.gl_texture);
    if (!src) return;
    const int w = int(src.width), h = int(src.height);
    if (w <= 0 || h <= 0) return;
    if (w != ahead_w_ || h != ahead_h_) {
        for (int l = 0; l < 2; l++)
            for (int s = 0; s < kAhead; s++) {
                mtl_->ahead_tex[l][s] = nil;
                ahead_have_[l][s] = false;
            }
        ahead_w_ = w;
        ahead_h_ = h;
    }
    const int l = frame.wide_layer;
    if (!mtl_->ahead_tex[l][slot]) {
        mtl_->ahead_tex[l][slot] = mtl::make_texture_array(w, h, 1, MTLPixelFormatBGRA8Unorm,
                                                           MTLTextureUsageShaderRead, MTLStorageModePrivate);
    }
    copy_tex_slice(mtl::command_buffer(), src, NSUInteger(l), mtl_->ahead_tex[l][slot], 0, NSUInteger(w), NSUInteger(h));
    ahead_have_[l][slot] = true;
}

bool GlPresenter::hold_ahead(int layer, int slot) {
    if (!mtl_ || layer < 0 || layer > 1 || slot < 0 || slot >= kAhead || !ahead_have_[layer][slot] ||
        !mtl_->ahead_tex[layer][slot]) {
        return false;
    }
    mtl_->held_tex[layer] = mtl_->ahead_tex[layer][slot];
    held_w_ = ahead_w_;
    held_h_ = ahead_h_;
    return true;
}

bool GlPresenter::keep_screen(const ntr::Frame& frame, int layer, bool held) {
    if (!mtl_ || layer < 0 || layer > 1) return false;
    int w = 0, h = 0, slice = 0;
    id<MTLTexture> src = mtl_->resolve_tex(frame, layer, held && mtl_->held_tex[layer], w, h, slice);
    if (!src || w <= 0 || h <= 0) return false;
    if (!mtl_->kept_tex || w != kept_w_ || h != kept_h_) {
        mtl_->kept_tex = mtl::make_texture_array(w, h, 1, MTLPixelFormatBGRA8Unorm,
                                                 MTLTextureUsageShaderRead, MTLStorageModePrivate);
        kept_w_ = w;
        kept_h_ = h;
        kept_tex_ = mtl_->kept_tex ? 1 : 0;
    }
    mtl_->end_encoder();
    copy_tex_slice(mtl_->cmd ? mtl_->cmd : mtl::command_buffer(), src, NSUInteger(slice), mtl_->kept_tex, 0,
                   NSUInteger(w), NSUInteger(h));
    return true;
}

bool GlPresenter::kept_screen(const Rect& where, bool smooth, float u0, float v0, float u1, float v1) {
    if (!mtl_ || !mtl_->kept_tex) return false;
    mtl_->cur_tex = mtl_->kept_tex;
    mtl_->cur_tex_smp = smooth ? mtl_->smp_linear : mtl_->smp_nearest;
    mtl_->u.mode = 0;
    mtl_->u.layer = 0.0f;
    mtl_->u.swap = 0;
    mtl_->draw_quad(width_, height_, where, u0, v0, u1, v1, 0.0f, over_, over_bend_, true);
    return true;
}

bool GlPresenter::draw_screen_filtered(const Rect& where, float u0, float v0, float u1, float v1, int tex_w, int tex_h,
                                       int grid_w, int grid_h, float layer_idx, int swap) {
    if (!mtl_ || screen_filter_ == ScreenFilter::None || !mtl_->pipe_filter) return false;
    id<MTLRenderCommandEncoder> e = mtl_->ensure_encoder(width_, height_);
    if (!e) return false;
    FilterUniforms fu{};
    fu.view[0] = float(width_);
    fu.view[1] = float(height_);
    fu.shift = shift_;
    fu.layer = layer_idx;
    fu.fade = fade_;
    fu.swap = swap;
    fu.filter_id = int(screen_filter_);
    const float span_u = std::max(1e-6f, u1 - u0);
    const float span_v = std::max(1e-6f, v1 - v0);
    const float src_w = std::max(1.0f, float(tex_w) * span_u);
    const float src_h = std::max(1.0f, float(tex_h) * span_v);
    fu.src[0] = src_w;
    fu.src[1] = src_h;
    fu.src[2] = 1.0f / src_w;
    fu.src[3] = 1.0f / src_h;
    const float gw = std::max(1.0f, float(grid_w) * span_u);
    const float gh = std::max(1.0f, float(grid_h) * span_v);
    fu.grid[0] = gw;
    fu.grid[1] = gh;
    fu.grid[2] = 1.0f / gw;
    fu.grid[3] = 1.0f / gh;
    fu.dst[0] = std::max(1.0f, where.w);
    fu.dst[1] = std::max(1.0f, where.h);
    fu.dst[2] = 1.0f / fu.dst[0];
    fu.dst[3] = 1.0f / fu.dst[1];
    fu.opts[0] = filter_strength_;
    fu.crop[0] = u0;
    fu.crop[1] = v0;
    fu.crop[2] = span_u;
    fu.crop[3] = span_v;
    fu.tex_info[0] = float(tex_w);
    fu.tex_info[1] = float(tex_h);

    float verts[24];
    mtl_->emit_quad_verts(where, u0, v0, u1, v1, 0.0f, over_, over_bend_, verts);
    const size_t off = mtl_->write_verts(verts, 6);
    [e setRenderPipelineState:mtl_->pipe_filter];
    [e setVertexBuffer:mtl_->vbuf[mtl_->ring_idx] offset:off atIndex:0];
    [e setVertexBytes:&fu length:sizeof(fu) atIndex:1];
    [e setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
    [e setFragmentTexture:mtl_->cur_tex ? mtl_->cur_tex : mtl_->dummy_array atIndex:0];
    [e setFragmentSamplerState:screen_filter_uses_nearest(screen_filter_) ? mtl_->smp_nearest : mtl_->smp_linear
                       atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    return true;
}

void GlPresenter::screen(const ntr::Frame& frame, int layer, const Rect& where, bool smooth, bool wide, bool held,
                         float v0, float v1, float c0, float c1) {
    if (!mtl_) return;
    const bool from_held = held && layer >= 0 && layer <= 1 && mtl_->held_tex[layer];
    int tex_w = 256, tex_h = 192, slice = 0;
    id<MTLTexture> tex = mtl_->resolve_tex(frame, layer, from_held, tex_w, tex_h, slice);
    if (!tex) return;
    const int ds_w = from_held ? (256 + 2 * ds_extra(frame, true))
                               : (frame.top && frame.bottom ? 256 : 256 + 2 * std::max(0, frame.wide_extra));

    float u0 = 0.0f, u1 = 1.0f;
    if (const int more = ds_extra(frame, from_held); more > 0 && !(wide && (layer == frame.wide_layer || from_held))) {
        const float total = 256.0f + 2.0f * float(more);
        u0 = float(more) / total;
        u1 = 1.0f - u0;
    }
    if (c0 != 0.0f || c1 != 1.0f) {
        const float span = u1 - u0;
        u1 = u0 + span * c1;
        u0 = u0 + span * c0;
    }

    mtl_->cur_tex = tex;
    mtl_->cur_tex_smp = smooth ? mtl_->smp_linear : mtl_->smp_nearest;
    const bool rounded = round_.alpha > 0.0f;

    if (!rounded && draw_screen_filtered(where, u0, v0, u1, v1, tex_w, tex_h, ds_w, 192, float(slice), 0)) return;

    // Spatial upscaler (FSR 1.0 EASU+RCAS or Snapdragon GSR 1) in native MSL.
    UpscalerInput ui{upscaler_.mode(), tex_w, tex_h, u0, v0, u1, v1, where.w, where.h,
                     frame.top && frame.bottom, rounded, offscreen_, screen_filter_ != ScreenFilter::None};
    if (!rounded && should_run_upscaler(ui)) {
        const UpscalerConstants uc = compute_upscaler_constants(tex_w, tex_h, u0, v0, u1, v1, where.w, where.h,
                                                                upscaler_.sharpness());
        if (upscaler_.mode() == Upscaler::Gsr && mtl_->pipe_gsr) {
            id<MTLRenderCommandEncoder> e = mtl_->ensure_encoder(width_, height_);
            if (e) {
                GsrUniforms gu{};
                gu.view[0] = float(width_);
                gu.view[1] = float(height_);
                gu.shift = shift_;
                gu.fade = fade_;
                std::memcpy(gu.crop_bounds, uc.crop_bounds, sizeof(gu.crop_bounds));
                gu.layer = slice;
                gu.swap = 0;
                gu.sharpness = uc.gsr_sharpness;
                float verts[24];
                mtl_->emit_quad_verts(where, 0, 0, 1, 1, 0.0f, over_, over_bend_, verts);
                const size_t off = mtl_->write_verts(verts, 6);
                [e setRenderPipelineState:mtl_->pipe_gsr];
                [e setVertexBuffer:mtl_->vbuf[mtl_->ring_idx] offset:off atIndex:0];
                [e setVertexBytes:&gu length:sizeof(gu) atIndex:1];
                [e setFragmentBytes:&gu length:sizeof(gu) atIndex:1];
                [e setFragmentTexture:tex atIndex:0];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
                return;
            }
        } else if (upscaler_.mode() == Upscaler::Fsr && mtl_->pipe_easu && mtl_->pipe_rcas) {
            if (!mtl_->easu_tex || mtl_->easu_w < uc.dst_w || mtl_->easu_h < uc.dst_h) {
                mtl_->easu_w = std::max(mtl_->easu_w, uc.dst_w);
                mtl_->easu_h = std::max(mtl_->easu_h, uc.dst_h);
                mtl_->easu_tex = mtl::make_texture_2d(mtl_->easu_w, mtl_->easu_h, MTLPixelFormatBGRA8Unorm,
                                                      MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget,
                                                      MTLStorageModePrivate);
            }
            if (mtl_->easu_tex && mtl_->cmd) {
                mtl_->end_encoder();
                MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = mtl_->easu_tex;
                rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLRenderCommandEncoder> ee = [mtl_->cmd renderCommandEncoderWithDescriptor:rp];
                [ee setViewport:MTLViewport{0, 0, double(uc.dst_w), double(uc.dst_h), 0, 1}];
                EasuUniforms eu{};
                std::memcpy(eu.con0, uc.easu_con0, sizeof(eu.con0));
                std::memcpy(eu.crop_bounds, uc.crop_bounds, sizeof(eu.crop_bounds));
                eu.layer = slice;
                eu.swap = 0;
                [ee setRenderPipelineState:mtl_->pipe_easu];
                [ee setFragmentBytes:&eu length:sizeof(eu) atIndex:1];
                [ee setFragmentTexture:tex atIndex:0];
                [ee drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [ee endEncoding];

                id<MTLRenderCommandEncoder> e = mtl_->ensure_encoder(width_, height_);
                if (e) {
                    RcasUniforms ru{};
                    ru.view[0] = float(width_);
                    ru.view[1] = float(height_);
                    ru.shift = shift_;
                    ru.fade = fade_;
                    ru.dst_size[0] = uc.dst_w;
                    ru.dst_size[1] = uc.dst_h;
                    ru.sharpness = uc.rcas_sharpness;
                    float verts[24];
                    mtl_->emit_quad_verts(where, 0, 0, 1, 1, 0.0f, over_, over_bend_, verts);
                    const size_t off = mtl_->write_verts(verts, 6);
                    [e setRenderPipelineState:mtl_->pipe_rcas];
                    [e setVertexBuffer:mtl_->vbuf[mtl_->ring_idx] offset:off atIndex:0];
                    [e setVertexBytes:&ru length:sizeof(ru) atIndex:1];
                    [e setFragmentBytes:&ru length:sizeof(ru) atIndex:1];
                    [e setFragmentTexture:mtl_->easu_tex atIndex:0];
                    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
                    return;
                }
            }
        }
    }

    mtl_->u.mode = rounded ? 9 : 0;
    mtl_->u.layer = float(slice);
    mtl_->u.swap = 0;
    if (rounded) {
        mtl_->u.rect[0] = where.x;
        mtl_->u.rect[1] = where.y;
        mtl_->u.rect[2] = where.w;
        mtl_->u.rect[3] = where.h;
        mtl_->u.radius = round_.radius;
        mtl_->u.color[0] = mtl_->u.color[1] = mtl_->u.color[2] = 1.0f;
        mtl_->u.color[3] = std::clamp(round_.alpha, 0.0f, 1.0f);
    }
    mtl_->draw_quad(width_, height_, where, u0, v0, u1, v1, 0.0f, over_, over_bend_, !rounded);
}

void GlPresenter::framed_screen(const ntr::Frame& frame, int layer, const Rect& where, float unit, float alpha,
                                bool wide, bool held, float v0, float v1, float c0, float c1, const Rect* inside,
                                int inside_layer) {
    if (!mtl_ || where.w <= 0 || where.h <= 0 || alpha <= 0.0f) return;
    const auto a = [&](float k) { return uint32_t(std::clamp(alpha * k, 0.0f, 1.0f) * 255.0f + 0.5f) << 24; };
    const float radius = unit * 0.02f, b = std::max(1.0f, unit * 0.006f);
    const Rect rim{where.x - b, where.y - b, where.w + 2 * b, where.h + 2 * b};
    round_rect({rim.x + unit * 0.006f, rim.y + unit * 0.008f, rim.w, rim.h}, radius + b, a(1.0f / 3.0f));
    round_rect(rim, radius + b, a(1.0f) | 0x2A2018u);
    round_ = {radius, alpha};
    const int x0 = inside ? std::clamp(int(std::lround(inside->x)), 0, width_) : 0;
    const int x1 = inside ? std::clamp(int(std::lround(inside->x + inside->w)), 0, width_) : 0;
    const int y0 = inside ? std::clamp(int(std::lround(inside->y + shift_)), 0, height_) : 0;
    const int y1 = inside ? std::clamp(int(std::lround(inside->y + inside->h + shift_)), 0, height_) : 0;
    if (x1 <= x0 || y1 <= y0 || inside_layer < 0 || inside_layer >= frame.layer_count ||
        !frame.layer[inside_layer].gl_texture) {
        screen(frame, layer, where, true, wide, held, v0, v1, c0, c1);
    } else {
        auto draw_part = [&](int l, int t, int r, int bt, bool is_inside) {
            if (r <= l || bt <= t) return;
            mtl_->apply_scissor(width_, height_, true, l, t, r - l, bt - t);
            if (is_inside) this->layer(frame, inside_layer, where, true, wide, c0, v0, c1, v1);
            else screen(frame, layer, where, true, wide, held, v0, v1, c0, c1);
        };
        draw_part(0, 0, width_, y0, false);
        draw_part(0, y1, width_, height_, false);
        draw_part(0, y0, x0, y1, false);
        draw_part(x1, y0, width_, y1, false);
        draw_part(x0, y0, x1, y1, true);
        mtl_->apply_scissor(width_, height_, false, 0, 0, 0, 0);
    }
    round_ = {};
}

void GlPresenter::round_glass(const ntr::Frame& frame, int layer, const Rect& where, float unit, bool wide, bool held) {
    const float d = where.h, rim = unit * 0.012f;
    if (d <= 0) return;
    const auto disc = [&](float grow, float dx, float dy, uint32_t argb) {
        round_rect({where.x - grow + dx, where.y - grow + dy, d + 2 * grow, d + 2 * grow}, d * 0.5f + grow, argb);
    };
    disc(rim * 1.6f, unit * 0.006f, unit * 0.01f, 0x5A2A2018u);
    disc(rim, 0, 0, 0xFF2A2018u);
    round_ = {d * 0.5f, 1.0f};
    screen(frame, layer, {where.x, where.y, d, d}, true, false, held, 0.0f, 1.0f, 0.125f, 0.875f);
    round_ = {};
    (void)wide;
}

void GlPresenter::backdrop(const ntr::Frame& frame, int layer, const Rect& where, float light, bool wide, bool held) {
    fill(where, 0xFF000000u);
    if (!mtl_ || !frame.gl_texture || layer < 0 || layer > 1) return;
    const bool from_held = held && mtl_->held_tex[layer];
    int w = 0, h = 0, slice = 0;
    id<MTLTexture> src = mtl_->resolve_tex(frame, layer, from_held, w, h, slice);
    if (!src || w <= 0 || h <= 0) return;
    static constexpr int kSizes[kBlurSteps][2] = {{256, 192}, {128, 96}, {64, 48}, {32, 24}};
    if (!mtl_->blur_tex[0]) {
        for (int i = 0; i < kBlurSteps; i++) {
            mtl_->blur_tex[i] = mtl::make_texture_array(kSizes[i][0], kSizes[i][1], 1, MTLPixelFormatBGRA8Unorm,
                                                        MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget,
                                                        MTLStorageModePrivate);
        }
    }
    float u0 = 0.0f, u1 = 1.0f;
    if (const int more = ds_extra(frame, from_held); more > 0 && !wide) {
        u0 = float(more) / float(256 + 2 * more);
        u1 = 1.0f - u0;
    }
    // Downsample cascade via linear-filtered render passes into blur_tex[0..3].
    mtl_->end_encoder();
    for (int i = 0; i < kBlurSteps; i++) {
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = mtl_->blur_tex[i];
        rp.colorAttachments[0].slice = 0;
        rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> be = [mtl_->cmd renderCommandEncoderWithDescriptor:rp];
        [be setViewport:MTLViewport{0, 0, double(kSizes[i][0]), double(kSizes[i][1]), 0, 1}];
        const float bu0 = i == 0 ? u0 : 0.0f, bu1 = i == 0 ? u1 : 1.0f;
        const float verts[24] = {
            0, 0, bu0, 0, float(kSizes[i][0]), 0, bu1, 0, float(kSizes[i][0]), float(kSizes[i][1]), bu1, 1,
            0, 0, bu0, 0, float(kSizes[i][0]), float(kSizes[i][1]), bu1, 1, 0, float(kSizes[i][1]), bu0, 1,
        };
        const size_t off = mtl_->write_verts(verts, 6);
        PresentUniforms bu{};
        bu.view[0] = float(kSizes[i][0]);
        bu.view[1] = float(kSizes[i][1]);
        bu.mode = 0;
        bu.layer = i == 0 ? float(slice) : 0.0f;
        bu.fade = 1.0f;
        bu.color[0] = bu.color[1] = bu.color[2] = bu.color[3] = 1.0f;
        [be setRenderPipelineState:mtl_->pipe_opaque];
        [be setVertexBuffer:mtl_->vbuf[mtl_->ring_idx] offset:off atIndex:0];
        [be setVertexBytes:&bu length:sizeof(bu) atIndex:1];
        [be setFragmentBytes:&bu length:sizeof(bu) atIndex:1];
        [be setFragmentTexture:i == 0 ? src : mtl_->blur_tex[i - 1] atIndex:0];
        [be setFragmentTexture:mtl_->dummy_2d atIndex:1];
        [be setFragmentTexture:mtl_->dummy_2d atIndex:2];
        [be setFragmentSamplerState:mtl_->smp_linear atIndex:0];
        [be setFragmentSamplerState:mtl_->smp_linear atIndex:1];
        [be setFragmentSamplerState:mtl_->smp_linear atIndex:2];
        [be drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
        [be endEncoding];
    }
    mtl_->cur_tex = mtl_->blur_tex[kBlurSteps - 1];
    mtl_->cur_tex_smp = mtl_->smp_linear;
    mtl_->u.mode = 5;
    mtl_->u.layer = 0.0f;
    mtl_->u.swap = 0;
    mtl_->u.color[0] = mtl_->u.color[1] = mtl_->u.color[2] = light;
    mtl_->u.color[3] = 1.0f;
    mtl_->draw_quad(width_, height_, where, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, over_, over_bend_, false);
}

void GlPresenter::continue_sides(const ntr::Frame& frame, int layer, const Rect& where, bool held, int half, uint32_t deep) {
    if (!mtl_) return;
    const bool from_held = held && layer >= 0 && layer <= 1 && mtl_->held_tex[layer];
    int w = 0, h = 0, slice = 0;
    id<MTLTexture> src = mtl_->resolve_tex(frame, layer, from_held, w, h, slice);
    const int extra = ds_extra(frame, from_held), edge = 128 + extra - half;
    if (edge <= 0 || !src) return;
    const float total = 256.0f + 2.0f * float(extra), in = float(edge) / total;
    mtl_->cur_tex = src;
    mtl_->cur_tex_smp = mtl_->smp_nearest;
    mtl_->u.mode = 8;
    mtl_->u.layer = float(slice);
    mtl_->u.rect[0] = in;
    mtl_->u.rect[1] = 1.0f / total;
    mtl_->u.rect[2] = 1.0f / 192.0f;
    mtl_->u.rect[3] = 0.0f;
    argb_to_float4(deep, mtl_->u.color);
    const float to = in + 4.0f / total;
    mtl_->draw_quad(width_, height_, {where.x, where.y, where.w * to, where.h}, 0, 0, to, 1, 0.0f, over_, over_bend_);
    mtl_->draw_quad(width_, height_, {where.x + where.w * (1 - to), where.y, where.w * to, where.h}, 1 - to, 0, 1, 1,
                    0.0f, over_, over_bend_);
}

bool GlPresenter::layer(const ntr::Frame& frame, int index, const Rect& where, bool smooth, bool wide, float u0,
                        float v0, float u1, float v1, float alpha) {
    if (!mtl_ || index < 0 || index >= frame.layer_count) return false;
    const ntr::Frame::LayerPicture& p = frame.layer[index];
    if (!p.gl_texture || p.width <= 0) return false;
    id<MTLTexture> tex = mtl::lookup_texture(p.gl_texture);
    if (!tex) return false;
    float a = 0, b = 1;
    if (p.width > 256 && !wide) {
        a = float(p.width - 256) * 0.5f / float(p.width);
        b = 1.0f - a;
    }
    const bool rounded = round_.alpha > 0.0f;
    mtl_->cur_tex = tex;
    mtl_->cur_tex_smp = smooth ? mtl_->smp_linear : mtl_->smp_nearest;
    mtl_->u.mode = rounded ? 9 : 5;
    mtl_->u.layer = 0.0f;
    mtl_->u.swap = 0;
    if (rounded) {
        mtl_->u.rect[0] = where.x;
        mtl_->u.rect[1] = where.y;
        mtl_->u.rect[2] = where.w;
        mtl_->u.rect[3] = where.h;
        mtl_->u.radius = round_.radius;
    }
    mtl_->u.color[0] = mtl_->u.color[1] = mtl_->u.color[2] = 1.0f;
    mtl_->u.color[3] = std::clamp(rounded ? round_.alpha : alpha, 0.0f, 1.0f);
    mtl_->draw_quad(width_, height_, where, a + (b - a) * u0, v0, a + (b - a) * u1, v1, 0.0f, over_, over_bend_);
    return true;
}


void GlPresenter::set_thumbnail(int slot, const uint32_t* pixels) {
    if (!mtl_ || slot < 0 || slot * 2 + 1 >= kThumbLayers || !pixels) return;
    [mtl_->thumb_tex replaceRegion:MTLRegionMake2D(0, 0, 256, 192)
                       mipmapLevel:0
                             slice:NSUInteger(slot * 2)
                         withBytes:pixels
                       bytesPerRow:256 * 4
                     bytesPerImage:256 * 192 * 4];
    [mtl_->thumb_tex replaceRegion:MTLRegionMake2D(0, 0, 256, 192)
                       mipmapLevel:0
                             slice:NSUInteger(slot * 2 + 1)
                         withBytes:pixels + 256 * 192
                       bytesPerRow:256 * 4
                     bytesPerImage:256 * 192 * 4];
}

void GlPresenter::thumbnail(int slot, int layer, const Rect& where) {
    if (!mtl_ || slot < 0 || slot * 2 + 1 >= kThumbLayers) return;
    mtl_->cur_tex = mtl_->thumb_tex;
    mtl_->cur_tex_smp = mtl_->smp_nearest;
    mtl_->u.mode = 0;
    mtl_->u.layer = float(slot * 2 + layer);
    mtl_->u.swap = 0;
    mtl_->draw_quad(width_, height_, where, 0, 0, 1, 1, 0.0f, over_, over_bend_, true);
}

void GlPresenter::flush() {
    if (!mtl_ || !mtl_->cmd) return;
    mtl_->end_encoder();
    [mtl_->cmd commit];
    mtl_->cmd = [mtl::command_queue() commandBuffer];
}

void GlPresenter::end() {
    if (!mtl_) return;
    if (!mtl_->cmd) {
        if (mtl_->frame_in_flight && mtl_->frame_sem) {
            mtl_->frame_in_flight = false;
            dispatch_semaphore_signal(mtl_->frame_sem);
        }
        return;
    }
    @autoreleasepool {
        mtl_->end_encoder();
        const uint64_t t0 = SDL_GetTicksNS();
        if (mtl_->drawable) [mtl_->cmd presentDrawable:mtl_->drawable];
        if (mtl_->frame_in_flight && mtl_->frame_sem) {
            dispatch_semaphore_t sem = mtl_->frame_sem;
            mtl_->frame_in_flight = false;
            [mtl_->cmd addCompletedHandler:^(id<MTLCommandBuffer>) {
                dispatch_semaphore_signal(sem);
            }];
        }
        [mtl_->cmd commit];
        swap_ms_ = double(SDL_GetTicksNS() - t0) / 1e6;
        mtl_->cmd = nil;
        mtl_->drawable = nil;
        mtl_->target = nil;
    }
}

bool GlPresenter::read_window(std::vector<uint32_t>& out, int& width, int& height) {
    if (!mtl_ || !mtl_->target || !mtl_->cmd) return false;
    mtl_->end_encoder();
    const int w = int(mtl_->target.width), h = int(mtl_->target.height);
    if (w <= 0 || h <= 0) return false;
    id<MTLBuffer> buf = [mtl::device() newBufferWithLength:size_t(w) * size_t(h) * 4
                                                   options:MTLResourceStorageModeShared];
    id<MTLBlitCommandEncoder> blit = [mtl_->cmd blitCommandEncoder];
    [blit copyFromTexture:mtl_->target
              sourceSlice:0
              sourceLevel:0
             sourceOrigin:MTLOriginMake(0, 0, 0)
               sourceSize:MTLSizeMake(NSUInteger(w), NSUInteger(h), 1)
                 toBuffer:buf
        destinationOffset:0
   destinationBytesPerRow:NSUInteger(w) * 4
 destinationBytesPerImage:NSUInteger(w) * NSUInteger(h) * 4];
    [blit endEncoding];
    [mtl_->cmd commit];
    [mtl_->cmd waitUntilCompleted];
    mtl_->cmd = [mtl::command_queue() commandBuffer];

    out.resize(size_t(w) * size_t(h));
    std::memcpy(out.data(), buf.contents, size_t(w) * size_t(h) * 4);
    for (uint32_t& p : out) p |= 0xFF000000u;
    width = w;
    height = h;
    return true;
}

bool GlPresenter::read_screens(const ntr::Frame& frame, std::vector<uint32_t>& out, int& width, int& height) {
    if (frame.top && frame.bottom) {
        width = 256;
        height = 384;
        out.resize(size_t(width) * height);
        std::memcpy(out.data(), frame.top, sizeof(uint32_t) * 256 * 192);
        std::memcpy(out.data() + 256 * 192, frame.bottom, sizeof(uint32_t) * 256 * 192);
        return true;
    }
    if (!frame.gl_texture) return false;
    id<MTLTexture> tex = mtl::lookup_texture(frame.gl_texture);
    if (!tex) return false;
    const int w = int(tex.width), h = int(tex.height);
    if (w <= 0 || h <= 0) return false;
    mtl::commit_and_wait();
    const size_t slice_bytes = size_t(w) * size_t(h) * 4;
    id<MTLBuffer> buf = [mtl::device() newBufferWithLength:slice_bytes * 2 options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> cmd = [mtl::command_queue() commandBuffer];
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    for (NSUInteger s = 0; s < 2; s++) {
        [blit copyFromTexture:tex
                  sourceSlice:s
                  sourceLevel:0
                 sourceOrigin:MTLOriginMake(0, 0, 0)
                   sourceSize:MTLSizeMake(NSUInteger(w), NSUInteger(h), 1)
                     toBuffer:buf
            destinationOffset:s * slice_bytes
       destinationBytesPerRow:NSUInteger(w) * 4
     destinationBytesPerImage:slice_bytes];
    }
    [blit endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    out.resize(size_t(w) * size_t(h) * 2);
    std::memcpy(out.data(), buf.contents, slice_bytes * 2);
    width = w;
    height = h * 2;
    return true;
}

bool GlPresenter::read_continue_screen(const ntr::Frame& frame, int layer, std::vector<uint32_t>& out, int& width,
                                       int& height) {
    if (!mtl_ || layer < 0 || layer > 1 || !(frame.gl_texture || (frame.top && frame.bottom))) return false;
    int source = 1;
    if (frame.gl_texture) {
        int tw = 0, th = 0;
        if (!mtl::texture_size(frame.gl_texture, tw, th) || tw <= 0 || th < 192 || th % 192) return false;
        source = th / 192;
    }
    const bool wide = frame.gl_texture && frame.wide_extra > 0 && layer == frame.wide_layer;
    const int scale = continue_capture::canvas_scale(source);
    const int w = (256 + (wide ? 2 * frame.wide_extra : 0)) * scale, h = 192 * scale;

    id<MTLTexture> off = mtl::make_texture_2d(w, h, MTLPixelFormatBGRA8Unorm,
                                              MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead,
                                              MTLStorageModePrivate);
    if (!off) return false;
    id<MTLTexture> prev_target = mtl_->target;
    id<MTLCommandBuffer> prev_cmd = mtl_->cmd;
    id<MTLRenderCommandEncoder> prev_enc = mtl_->enc;
    const int prev_w = width_, prev_h = height_;
    const bool prev_dirty = mtl_->encoder_dirty, prev_off = offscreen_;

    if (prev_enc) [prev_enc endEncoding], mtl_->enc = nil;
    mtl::commit();
    mtl_->cmd = [mtl::command_queue() commandBuffer];
    mtl_->target = off;
    mtl_->encoder_dirty = false;
    width_ = w;
    height_ = h;
    offscreen_ = true;

    screen(frame, layer, {0, 0, float(w), float(h)}, false, wide);
    HudMove hud[32]{};
    const int hud_count = wide ? std::clamp(frame.hud_moves, 0, 32) : 0;
    for (int i = 0; i < hud_count; i++) {
        const auto& m = frame.hud_move[i];
        hud[i] = {m.x0, m.y0, m.x1, m.y1, m.dx};
    }
    draw_hd_text(layer, {0, 0, float(w), float(h)}, wide ? frame.wide_extra : 0, hud_count ? hud : nullptr, hud_count);
    mtl_->end_encoder();
    const size_t bytes = size_t(w) * size_t(h) * 4;
    id<MTLBuffer> buf = [mtl::device() newBufferWithLength:bytes options:MTLResourceStorageModeShared];
    id<MTLBlitCommandEncoder> blit = [mtl_->cmd blitCommandEncoder];
    [blit copyFromTexture:off
              sourceSlice:0
              sourceLevel:0
             sourceOrigin:MTLOriginMake(0, 0, 0)
               sourceSize:MTLSizeMake(NSUInteger(w), NSUInteger(h), 1)
                 toBuffer:buf
        destinationOffset:0
   destinationBytesPerRow:NSUInteger(w) * 4
 destinationBytesPerImage:bytes];
    [blit endEncoding];
    [mtl_->cmd commit];
    [mtl_->cmd waitUntilCompleted];

    out.resize(size_t(w) * size_t(h));
    std::memcpy(out.data(), buf.contents, bytes);
    width = w;
    height = h;

    mtl_->target = prev_target;
    mtl_->cmd = prev_cmd;
    mtl_->enc = nil;
    mtl_->encoder_dirty = prev_dirty;
    width_ = prev_w;
    height_ = prev_h;
    offscreen_ = prev_off;
    return true;
}

void set_gl_attributes() {}

}  // namespace ntr
