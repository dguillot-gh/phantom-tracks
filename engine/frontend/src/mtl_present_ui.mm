// UI, text, font atlas, sprite, and image drawing methods for the Apple Metal presenter.
#include "mtl_present_impl.hpp"

namespace ntr {

void GlPresenter::image(int slot, const uint32_t* argb, int w, int h, const Rect& where, bool smooth, float alpha,
                        float u0, float v0, float u1, float v1) {
    if (!mtl_ || slot < 0 || slot >= kImageSlots || w <= 0 || h <= 0) return;
    if (!argb && (!mtl_->image_tex[slot] || image_w_[slot] != w || image_h_[slot] != h)) return;
    if (argb) {
        if (!mtl_->image_tex[slot] || image_w_[slot] != w || image_h_[slot] != h) {
            mtl_->image_tex[slot] = mtl::make_texture_array(w, h, 1, MTLPixelFormatBGRA8Unorm,
                                                            MTLTextureUsageShaderRead, MTLStorageModeShared);
            image_w_[slot] = w;
            image_h_[slot] = h;
        }
        [mtl_->image_tex[slot] replaceRegion:MTLRegionMake2D(0, 0, NSUInteger(w), NSUInteger(h))
                                 mipmapLevel:0
                                       slice:0
                                   withBytes:argb
                                 bytesPerRow:NSUInteger(w) * 4
                               bytesPerImage:NSUInteger(w) * NSUInteger(h) * 4];
    }
    mtl_->cur_tex = mtl_->image_tex[slot];
    mtl_->cur_tex_smp = smooth ? mtl_->smp_linear : mtl_->smp_nearest;
    mtl_->u.mode = 5;
    mtl_->u.layer = 0.0f;
    mtl_->u.swap = 0;
    mtl_->u.color[0] = mtl_->u.color[1] = mtl_->u.color[2] = 1.0f;
    mtl_->u.color[3] = std::clamp(alpha, 0.0f, 1.0f);
    mtl_->draw_quad(width_, height_, where, u0, v0, u1, v1, 0.0f, over_, over_bend_);
}

static void join_e(int codepoint, unsigned char* bmp, int w, int h, float left, float base, float cap) {
    if (codepoint != 'e' && !(codepoint >= 0xE8 && codepoint <= 0xEB)) return;
    const float x0 = left + 0.15f * cap, x1 = left + 0.26f * cap, y1 = base - 0.3227f * cap;
    const auto share = [](float a, float b, int at) { return std::clamp(std::min(b, float(at + 1)) - std::max(a, float(at)), 0.0f, 1.0f); };
    for (int x = std::max(0, int(x0)); x < std::min(w, int(std::ceil(x1))); ++x) {
        const float y0 = base - (0.4135f + ((float(x) + 0.5f - left) / cap - 0.17f) * 0.0825f) * cap;
        for (int y = std::max(0, int(y0)); y < std::min(h, int(std::ceil(y1))); ++y) {
            unsigned char& p = bmp[y * w + x];
            p = std::max(p, static_cast<unsigned char>(255.0f * share(x0, x1, x) * share(y0, y1, y)));
        }
    }
}

void GlPresenter::reset_hd_atlas(float px_height) {
    if (!mtl_) return;
    mtl_->hd_font_tex = mtl_->make_r8_atlas(kHdAtlasSize);
    hd_atlas_px_ = px_height;
    hd_pen_x_ = 1;
    hd_pen_y_ = 1;
    hd_row_h_ = 0;
    hd_glyphs_.clear();
}

const GlPresenter::HdAtlasGlyph* GlPresenter::get_hd_glyph(uint16_t codepoint, bool thin) {
    if (!mtl_) return nullptr;
    const uint32_t key = codepoint | (thin ? 0x10000u : 0u);
    if (auto it = hd_glyphs_.find(key); it != hd_glyphs_.end()) return &it->second;
    const stbtt_fontinfo* font = game::hd_font_info();
    if (!font || !mtl_->hd_font_tex || hd_atlas_px_ <= 0.0f) return nullptr;
    int hx0 = 0, hy0 = 0, hx1 = 0, hy1 = 0;
    stbtt_GetCodepointBox(font, 'H', &hx0, &hy0, &hx1, &hy1);
    const float cap_units = float(hy1 - hy0);
    const float scale = (cap_units > 10.0f) ? (hd_atlas_px_ / cap_units) : stbtt_ScaleForPixelHeight(font, hd_atlas_px_ * 1.5f);
    int w = 0, h = 0, xoff = 0, yoff = 0;
    unsigned char* bmp = icons::is_icon(codepoint)
                             ? icons::bitmap(codepoint, hd_atlas_px_, &w, &h, &xoff, &yoff)
                             : stbtt_GetCodepointBitmap(font, scale, scale, int(codepoint), &w, &h, &xoff, &yoff);
    if (bmp && w > 0 && h > 0 && !icons::is_icon(codepoint)) {
        int ex0 = 0, ey0 = 0, ex1 = 0, ey1 = 0;
        stbtt_GetCodepointBox(font, int(codepoint), &ex0, &ey0, &ex1, &ey1);
        join_e(int(codepoint), bmp, w, h, float(ex0) * scale - float(xoff), float(-yoff), hd_atlas_px_);
    }
    std::vector<unsigned char> thick;
    HdAtlasGlyph g;
    if (bmp && w > 0 && h > 0 && !thin && !icons::is_icon(codepoint)) {
        const float reach = 0.013f * hd_atlas_px_;
        const int r = thicken_bmp(bmp, w, h, reach, thick);
        xoff -= r, yoff -= r;
        g.pad = float(r) - reach;
    }
    g.w = w;
    g.h = h;
    g.xoff = xoff;
    g.yoff = yoff;
    if (icons::is_icon(codepoint)) {
        g.advance = float(w + std::max(0, xoff));
    } else {
        int adv = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(font, int(codepoint), &adv, &lsb);
        g.advance = float(adv) * scale;
    }
    if (bmp && w > 0 && h > 0) {
        if (hd_pen_x_ + w + 1 > kHdAtlasSize) {
            hd_pen_x_ = 1;
            hd_pen_y_ += hd_row_h_ + 1;
            hd_row_h_ = 0;
        }
        if (hd_pen_y_ + h + 1 <= kHdAtlasSize) {
            [mtl_->hd_font_tex replaceRegion:MTLRegionMake2D(NSUInteger(hd_pen_x_), NSUInteger(hd_pen_y_),
                                                              NSUInteger(w), NSUInteger(h))
                                 mipmapLevel:0
                                   withBytes:thick.empty() ? bmp : thick.data()
                                 bytesPerRow:NSUInteger(w)];
            const float inv = 1.0f / float(kHdAtlasSize);
            g.u0 = float(hd_pen_x_) * inv;
            g.v0 = float(hd_pen_y_) * inv;
            g.u1 = float(hd_pen_x_ + w) * inv;
            g.v1 = float(hd_pen_y_ + h) * inv;
            g.empty = false;
            hd_pen_x_ += w + 1;
            hd_row_h_ = std::max(hd_row_h_, h);
        }
    }
    if (bmp) stbtt_FreeBitmap(bmp, nullptr);
    return &hd_glyphs_.emplace(key, g).first->second;
}

void GlPresenter::draw_hd_text(int layer, const Rect& where, int wide_extra, const HudMove* hud, int hud_count,
                               const Rect* clip_r) {
    if (!mtl_) return;
    game::hd_text_draw_list(layer, hd_scratch_);
    if (hd_scratch_.empty() || where.w <= 0.0f || where.h <= 0.0f || !game::hd_font_info()) return;
    const float sx = where.w / (256.0f + 2.0f * float(wide_extra));
    const float sy = where.h / 192.0f;
    constexpr float kCapDsPx = 10.6f, kIconCapDsPx = 9.2f;
    const bool letters = std::any_of(hd_scratch_.begin(), hd_scratch_.end(),
                                     [](const HdGlyph& g) { return !g.ds_drawn && !icons::is_icon(g.codepoint); });
    const float target_cap_px = std::clamp(std::round((letters ? kCapDsPx : kIconCapDsPx) * sy), 16.0f, 96.0f);
    if (!mtl_->hd_font_tex || target_cap_px - hd_atlas_px_ > std::max(3.0f, hd_atlas_px_ * 0.15f)) {
        reset_hd_atlas(target_cap_px);
    }
    const Rect& cr = clip_r ? *clip_r : where;
    mtl_->apply_scissor(width_, height_, true, int(std::floor(cr.x)), int(std::floor(cr.y)),
                        int(std::ceil(cr.w)), int(std::ceil(cr.h)));
    const BentOver bent(*this, cr);
    mtl_->u.mode = 2;
    mtl_->cur_font = mtl_->hd_font_tex;
    const size_t count = hd_scratch_.size();
    hd_xs_.resize(count);
    for (size_t k = 0; k < count; ++k) {
        const HdGlyph& g = hd_scratch_[k];
        float ds_x = g.ds_x;
        for (int i = 0; i < hud_count; ++i) {
            const HudMove& m = hud[i];
            if (g.box_x0 >= float(m.x0) - 1.0f && g.box_x1 <= float(m.x1) + 1.0f &&
                g.box_y0 >= float(m.y0) - 1.0f && g.box_y1 <= float(m.y1) + 1.0f) {
                ds_x += float(m.dx);
                break;
            }
        }
        hd_xs_[k] = ds_x;
    }
    for (size_t k = 0; k < count; ++k) {
        const HdGlyph& g = hd_scratch_[k];
        if (g.ds_drawn) continue;
        const HdAtlasGlyph* ag = get_hd_glyph(g.codepoint);
        if (!ag || ag->empty) continue;
        const float cell_ratio = g.cell_h / 16.0f;
        const bool icon = icons::is_icon(g.codepoint);
        const float cap = (icon ? kIconCapDsPx : kCapDsPx) * cell_ratio / hd_atlas_px_;
        const float scale_y = cap * sy;
        const float left = where.x + (hd_xs_[k] + float(wide_extra)) * sx;
        const float ink = float(ag->w) - 2.0f * ag->pad;
        const float fit = icon ? ink * cap : hd_layout::fit(ink * cap, g.slot_w);
        const float scale_x = fit * sx / std::max(ink, 1.0f);
        const float draw_w = float(ag->w) * scale_x;
        const float draw_h = float(ag->h) * scale_y;
        const float draw_x = left + ((icon ? std::max(1.0f, g.char_w) : g.slot_w) * sx - draw_w) * 0.5f;
        const float base_y = where.y + (g.ds_y + g.baseline - (icon ? 1.5f : 0.3f * cell_ratio)) * sy;
        const float draw_y = base_y + float(ag->yoff) * scale_y;
        const float cut_y0 = std::max(draw_y, where.y + g.clip_y0 * sy);
        const float cut_y1 = std::min(draw_y + draw_h, where.y + g.clip_y1 * sy);
        if (cut_y1 <= cut_y0 || draw_h <= 0.0f) continue;
        const float dv = (ag->v1 - ag->v0) / draw_h;
        const float v0 = ag->v0 + (cut_y0 - draw_y) * dv;
        const float v1 = ag->v0 + (cut_y1 - draw_y) * dv;
        const float r = float((g.argb >> 16) & 0xFFu) / 255.0f;
        const float gr = float((g.argb >> 8) & 0xFFu) / 255.0f;
        const float b = float(g.argb & 0xFFu) / 255.0f;
        if (0.299f * r + 0.587f * gr + 0.114f * b > 0.45f) {
            argb_to_float4(0x80000000u, mtl_->u.color);
            mtl_->draw_quad(width_, height_, {draw_x + 0.45f * sx, cut_y0 + 0.65f * sy, draw_w, cut_y1 - cut_y0},
                            ag->u0, v0, ag->u1, v1, 0.0f, over_, over_bend_);
        }
        argb_to_float4(g.argb, mtl_->u.color);
        if (g.bold) {
            static constexpr float kRound[][2] = {{-1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 1.0f},
                                                  {-0.7f, -0.7f}, {0.7f, -0.7f}, {-0.7f, 0.7f}, {0.7f, 0.7f}};
            const float thick = 0.18f * cell_ratio;
            for (const auto& [ox, oy] : kRound) {
                mtl_->draw_quad(width_, height_,
                                {draw_x + ox * thick * sx, cut_y0 + oy * thick * sy, draw_w, cut_y1 - cut_y0},
                                ag->u0, v0, ag->u1, v1, 0.0f, over_, over_bend_);
            }
        }
        mtl_->draw_quad(width_, height_, {draw_x, cut_y0, draw_w, cut_y1 - cut_y0},
                        ag->u0, v0, ag->u1, v1, 0.0f, over_, over_bend_);
    }
    mtl_->apply_scissor(width_, height_, false, 0, 0, 0, 0);
}

void GlPresenter::draw_top_subtitles_on_bottom(const Rect& where, int wide_extra, float ui, float box) {
    if (!mtl_) return;
    game::hd_text_draw_list(0, hd_scratch_);
    if (hd_scratch_.empty() || where.w <= 0.0f || where.h <= 0.0f || !game::hd_font_info()) return;
    constexpr float kDsW = 256.0f, kDsH = 192.0f, kBoxY0 = 139.0f, kLineTopPad = 5.0f;
    constexpr float kLineSpacing = 13.5f, kLineMergeTol = 3.5f, kHdLoose = 0.35f;
    const float kCapDsPx = box != 0 ? 9.0f : 7.4f;
    const float sx = where.w / (kDsW + 2.0f * float(wide_extra));
    const float sy = where.h / kDsH;
    const float target_cap_px = std::clamp(std::round(kCapDsPx * sy), 14.0f, 76.0f);
    if (!mtl_->hd_font_tex || target_cap_px - hd_atlas_px_ > std::max(3.0f, hd_atlas_px_ * 0.15f)) {
        reset_hd_atlas(target_cap_px);
    }
    const bool laid = box != 0 && std::none_of(hd_scratch_.begin(), hd_scratch_.end(),
                                               [](const HdGlyph& g) { return g.ds_drawn; });
    if (laid) {
        const stbtt_fontinfo* font = game::hd_font_info();
        int hx0 = 0, hy0 = 0, hx1 = 0, hy1 = 0, space = 0, lsb = 0;
        stbtt_GetCodepointBox(font, 'H', &hx0, &hy0, &hx1, &hy1);
        const float to_ds = kCapDsPx / std::max(1.0f, float(hy1 - hy0));
        stbtt_GetCodepointHMetrics(font, ' ', &space, &lsb);
        hd_xs_.resize(hd_scratch_.size());
        hd_adv_.resize(hd_scratch_.size());
        for (size_t k = 0; k < hd_scratch_.size(); ++k) {
            const HdGlyph& g = hd_scratch_[k];
            hd_xs_[k] = g.ds_x;
            hd_adv_[k] = std::max(1.0f, g.char_w);
            if (icons::is_icon(g.codepoint)) continue;
            int adv = 0;
            stbtt_GetCodepointHMetrics(font, int(g.codepoint), &adv, &lsb);
            if (k + 1 < hd_scratch_.size())
                adv += stbtt_GetCodepointKernAdvance(font, int(g.codepoint), int(hd_scratch_[k + 1].codepoint));
            hd_adv_[k] = (float(adv) * to_ds + kHdLoose) * g.cell_h / 16.0f;
        }
        hd_layout::tighten(hd_scratch_, hd_xs_, hd_adv_, float(space) * to_ds, hd_left_);
    }
    struct SubLine { float y = 0, min_x = 9999, max_x = -9999, shift_x = 0; std::vector<size_t> indices; };
    std::vector<SubLine> lines;
    for (size_t i = 0; i < hd_scratch_.size(); ++i) {
        const HdGlyph& g = hd_scratch_[i];
        auto it = std::find_if(lines.begin(), lines.end(),
                               [&](const SubLine& l) { return std::fabs(g.ds_y - l.y) <= kLineMergeTol; });
        if (it != lines.end()) it->indices.push_back(i);
        else lines.push_back({g.ds_y, 9999, -9999, 0, {i}});
    }
    if (lines.empty()) return;
    std::sort(lines.begin(), lines.end(), [](const SubLine& a, const SubLine& b) { return a.y < b.y; });
    bool has_visible = false;
    for (SubLine& line : lines) {
        for (size_t idx : line.indices) {
            const HdGlyph& g = hd_scratch_[idx];
            const HdAtlasGlyph* ag = get_hd_glyph(g.codepoint, g.ds_drawn);
            if (!ag || ag->empty) continue;
            line.min_x = std::min(line.min_x, laid ? hd_left_[idx] : g.ds_x);
            line.max_x = std::max(line.max_x, laid ? hd_left_[idx] + hd_adv_[idx]
                                                   : g.ds_x + std::max(g.slot_w, float(g.char_w)));
        }
        if (line.max_x > line.min_x) {
            has_visible = true;
            line.shift_x = (kDsW - (line.max_x - line.min_x)) * 0.5f - line.min_x;
        }
    }
    if (!has_visible) return;
    float box_dy = 0;
    if (box != 0) {
        float widest = 0;
        for (const SubLine& line : lines) widest = std::max(widest, line.max_x - line.min_x);
        const float pad = 7.0f * sy, bw = widest * sx + 2 * pad, bh = (float(lines.size()) * kLineSpacing + 6.0f) * sy;
        const float by = box > 0 ? where.y + where.h * box - bh : where.y - where.h * box;
        const Rect b{where.x + (where.w - bw) * 0.5f, by, bw, bh};
        round_rect({b.x + sy * 0.6f, b.y + sy * 1.2f, b.w, b.h}, bh * 0.3f, 0x5A10140Cu);
        round_rect(b, bh * 0.3f, 0xF0F3F0E2u);
        box_dy = by - (where.y + (kBoxY0 + kLineTopPad - 2.0f) * sy);
    }
    mtl_->apply_scissor(width_, height_, true, int(std::floor(where.x)), int(std::floor(where.y)),
                        int(std::ceil(where.w)), int(std::ceil(where.h)));
    mtl_->u.mode = 2;
    mtl_->cur_font = mtl_->hd_font_tex;
    static constexpr float kOutlineOffsets[][2] = {
        {-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-0.7f, -0.7f}, {0.7f, -0.7f}, {-0.7f, 0.7f}, {0.7f, 0.7f}, {1.4f, 1.6f},
    };
    const float inv_atlas_px = 1.0f / hd_atlas_px_;
    const float baseline_scale = kCapDsPx / 9.2f;
    for (size_t l = 0; l < lines.size(); ++l) {
        const float line_ds_y = kBoxY0 + kLineTopPad + float(l) * kLineSpacing;
        for (size_t idx : lines[l].indices) {
            const HdGlyph& g = hd_scratch_[idx];
            const HdAtlasGlyph* ag = get_hd_glyph(g.codepoint, g.ds_drawn);
            if (!ag || ag->empty) continue;
            const float cell_ratio = g.cell_h / 16.0f;
            const float scale_x = kCapDsPx * cell_ratio * sx * inv_atlas_px;
            const float scale_y = kCapDsPx * cell_ratio * sy * inv_atlas_px;
            const float slot_left = where.x + (g.ds_x + lines[l].shift_x + float(wide_extra)) * sx;
            const float slot_w = std::max(1.0f, g.slot_w) * sx;
            const float max_w = std::max(slot_w, std::max(1.0f, g.char_w) * sx) * 1.08f;
            const float draw_w = std::min(float(ag->w) * scale_x, max_w);
            const float draw_h = float(ag->h) * scale_y;
            const float draw_x = slot_left + (slot_w - draw_w) * 0.5f;
            const float base_y = where.y + (line_ds_y + g.baseline * baseline_scale - 1.0f) * sy + box_dy;
            const float draw_y = base_y + float(ag->yoff) * scale_y;
            if (box != 0) {
                const int r = int(g.argb >> 16 & 0xFF), gr = int(g.argb >> 8 & 0xFF), bl = int(g.argb & 0xFF);
                const bool plain = std::max({r, gr, bl}) - std::min({r, gr, bl}) < 48;
                argb_to_float4(plain ? 0xFF2A241Au : g.argb, mtl_->u.color);
                if (!laid) {
                    mtl_->draw_quad(width_, height_, {draw_x, draw_y, draw_w, draw_h}, ag->u0, ag->v0, ag->u1, ag->v1,
                                    0.0f, over_, over_bend_);
                } else {
                    const float full_w = float(ag->w) * scale_x;
                    const float left = where.x + (hd_left_[idx] + lines[l].shift_x + float(wide_extra)) * sx;
                    const float at = icons::is_icon(g.codepoint) ? left + (hd_adv_[idx] * sx - full_w) * 0.5f
                                                                 : left + float(ag->xoff) * scale_x;
                    mtl_->draw_quad(width_, height_, {at, draw_y, full_w, draw_h}, ag->u0, ag->v0, ag->u1, ag->v1,
                                    0.0f, over_, over_bend_);
                }
                continue;
            }
            argb_to_float4(0xF0000000u, mtl_->u.color);
            for (const auto& [ox, oy] : kOutlineOffsets) {
                mtl_->draw_quad(width_, height_, {draw_x + ox * ui, draw_y + oy * ui, draw_w, draw_h},
                                ag->u0, ag->v0, ag->u1, ag->v1, 0.0f, over_, over_bend_);
            }
            argb_to_float4((g.argb & 0x00FFFFFFu) == 0 ? 0xFFFFFFFFu : g.argb, mtl_->u.color);
            mtl_->draw_quad(width_, height_, {draw_x, draw_y, draw_w, draw_h}, ag->u0, ag->v0, ag->u1, ag->v1,
                            0.0f, over_, over_bend_);
        }
    }
    mtl_->apply_scissor(width_, height_, false, 0, 0, 0, 0);
}

void GlPresenter::fill(const Rect& where, uint32_t argb) {
    if (!mtl_) return;
    mtl_->u.mode = 1;
    argb_to_float4(argb, mtl_->u.color);
    mtl_->draw_quad(width_, height_, where, 0, 0, 0, 0, 0.0f, over_, over_bend_);
}

void GlPresenter::soft_shadow(const Rect& box, float reach, uint32_t argb) {
    if (!mtl_) return;
    mtl_->u.mode = 6;
    argb_to_float4(argb, mtl_->u.color);
    mtl_->u.rect[0] = box.x;
    mtl_->u.rect[1] = box.y;
    mtl_->u.rect[2] = box.x + box.w;
    mtl_->u.rect[3] = box.y + box.h;
    mtl_->u.radius = reach;
    mtl_->draw_quad(width_, height_, {box.x - reach, box.y - reach, box.w + 2.0f * reach, box.h + 2.0f * reach},
                    0, 0, 1, 1, 0.0f, {}, 0.0f);
}

void GlPresenter::set_sprite_atlas(const SpriteAtlas& atlas) {
    if (!mtl_ || atlas.width <= 0 || atlas.height <= 0) return;
    mtl_->sprite_tex = mtl::make_texture_2d(atlas.width, atlas.height, MTLPixelFormatRGBA8Unorm,
                                            MTLTextureUsageShaderRead, MTLStorageModeShared);
    [mtl_->sprite_tex replaceRegion:MTLRegionMake2D(0, 0, NSUInteger(atlas.width), NSUInteger(atlas.height))
                        mipmapLevel:0
                          withBytes:atlas.rgba.data()
                        bytesPerRow:NSUInteger(atlas.width) * 4];
    sprite_w_ = atlas.width;
    sprite_h_ = atlas.height;
}

void GlPresenter::update_sprite(const SpriteRect& r, const uint32_t* rgba) {
    if (!mtl_ || !mtl_->sprite_tex || r.w <= 0 || !rgba) return;
    [mtl_->sprite_tex replaceRegion:MTLRegionMake2D(NSUInteger(r.x), NSUInteger(r.y), NSUInteger(r.w), NSUInteger(r.h))
                        mipmapLevel:0
                          withBytes:rgba
                        bytesPerRow:NSUInteger(r.w) * 4];
}

void GlPresenter::sprite(const SpriteRect& src, const Rect& dst, bool silhouette, uint32_t silhouette_argb, float alpha,
                         float angle) {
    if (!mtl_ || !mtl_->sprite_tex || src.w <= 0) return;
    mtl_->cur_image = mtl_->sprite_tex;
    mtl_->cur_image_smp = mtl_->smp_nearest;
    mtl_->u.mode = 7;
    argb_to_float4(silhouette_argb, mtl_->u.color);
    mtl_->u.radius = silhouette ? 1.0f : 0.0f;
    mtl_->u.border = alpha;
    const float sw = float(sprite_w_), sh = float(sprite_h_);
    mtl_->draw_quad(width_, height_, dst, float(src.x) / sw, float(src.y) / sh,
                    float(src.x + src.w) / sw, float(src.y + src.h) / sh, angle, over_, over_bend_);
}

void GlPresenter::set_rom_font(const RomFont& font) {
    if (!mtl_ || !font.ok()) return;
    mtl_->rom_font_tex = mtl::make_texture_2d(font.atlas_w, font.atlas_h, MTLPixelFormatR8Unorm,
                                              MTLTextureUsageShaderRead, MTLStorageModeShared);
    [mtl_->rom_font_tex replaceRegion:MTLRegionMake2D(0, 0, NSUInteger(font.atlas_w), NSUInteger(font.atlas_h))
                          mipmapLevel:0
                            withBytes:font.coverage.data()
                          bytesPerRow:NSUInteger(font.atlas_w)];
    rom_font_ = font;
    rom_font_.coverage.assign(1, 0);
}

float GlPresenter::rom_text_width(float scale, const std::string& s) const {
    if (!mtl_ || !mtl_->rom_font_tex) return 10.0f * scale * float(s.size());
    float w = 0;
    for (const unsigned char c : s) {
        const RomFont::Glyph& g = rom_font_.glyph[c];
        w += float(g.ok ? g.advance : rom_font_.cell_w / 2) * scale;
    }
    return w;
}

float GlPresenter::rom_text(float x, float y, float scale, const std::string& s, uint32_t argb) {
    if (!mtl_ || !mtl_->rom_font_tex) return text(x, y + 3.0f * scale, 10.0f * scale, s, argb);
    mtl_->u.mode = 2;
    argb_to_float4(argb, mtl_->u.color);
    mtl_->cur_font = mtl_->rom_font_tex;
    const float aw = float(rom_font_.atlas_w), ah = float(rom_font_.atlas_h);
    float cx = x;
    for (const unsigned char c : s) {
        const RomFont::Glyph& g = rom_font_.glyph[c];
        if (g.ok && g.width > 0) {
            const float u0 = float(rom_font_.cell_x(c)), v0 = float(rom_font_.cell_y(c));
            mtl_->draw_quad(width_, height_,
                            {cx + float(g.left) * scale, y, float(g.width) * scale, float(rom_font_.cell_h) * scale},
                            u0 / aw, v0 / ah, (u0 + float(g.width)) / aw, (v0 + float(rom_font_.cell_h)) / ah,
                            0.0f, over_, over_bend_);
        }
        cx += float(g.ok ? g.advance : rom_font_.cell_w / 2) * scale;
    }
    return cx - x;
}

const GlPresenter::LabelGlyph* GlPresenter::get_label_glyph(uint32_t codepoint) {
    if (!mtl_) return nullptr;
    if (auto it = label_glyphs_.find(codepoint); it != label_glyphs_.end()) return &it->second;
    const stbtt_fontinfo* font = game::ui_font_info();
    if (!font) return nullptr;
    if (!mtl_->label_tex) {
        mtl_->label_tex = mtl_->make_r8_atlas(kLabelAtlas);
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetCodepointBox(font, 'H', &x0, &y0, &x1, &y1);
        label_scale_ = y1 - y0 > 10 ? kLabelPx / float(y1 - y0) : stbtt_ScaleForPixelHeight(font, kLabelPx * 1.4f);
    }
    LabelGlyph lg;
    int adv = 0, lsb = 0;
    stbtt_GetCodepointHMetrics(font, int(codepoint), &adv, &lsb);
    const bool icon = icons::is_icon(codepoint);
    lg.advance = icon ? icons::advance(codepoint, kLabelPx) : float(adv) * label_scale_;
    int w = 0, h = 0, xoff = 0, yoff = 0;
    unsigned char* bmp = icon ? icons::bitmap(codepoint, kLabelPx, &w, &h, &xoff, &yoff)
                              : stbtt_GetCodepointBitmap(font, label_scale_, label_scale_, int(codepoint), &w, &h, &xoff, &yoff);
    HdAtlasGlyph& g = lg.g;
    g.w = w, g.h = h, g.xoff = xoff, g.yoff = yoff;
    if (bmp && w > 0 && h > 0) {
        if (label_pen_x_ + w + 1 > kLabelAtlas) label_pen_x_ = 1, label_pen_y_ += label_row_h_ + 1, label_row_h_ = 0;
        if (label_pen_y_ + h + 1 <= kLabelAtlas) {
            [mtl_->label_tex replaceRegion:MTLRegionMake2D(NSUInteger(label_pen_x_), NSUInteger(label_pen_y_),
                                                           NSUInteger(w), NSUInteger(h))
                               mipmapLevel:0
                                 withBytes:bmp
                               bytesPerRow:NSUInteger(w)];
            const float inv = 1.0f / float(kLabelAtlas);
            g.u0 = float(label_pen_x_) * inv, g.v0 = float(label_pen_y_) * inv;
            g.u1 = float(label_pen_x_ + w) * inv, g.v1 = float(label_pen_y_ + h) * inv;
            g.empty = false;
            label_pen_x_ += w + 1;
            label_row_h_ = std::max(label_row_h_, h);
        }
    }
    if (bmp) stbtt_FreeBitmap(bmp, nullptr);
    return &label_glyphs_.emplace(codepoint, lg).first->second;
}

float GlPresenter::label(float x, float y, float cap, const std::string& s, uint32_t fill, uint32_t fill_top,
                         uint32_t outline, float outline_px, float alpha, bool draw) {
    if (!mtl_) return 0;
    const std::vector<uint32_t> cps = utf8_to_codepoints(s);
    const float k = cap / kLabelPx;
    float w = 0;
    for (uint32_t cp : cps)
        if (const LabelGlyph* g = get_label_glyph(cp)) w += g->advance * k;
    if (!draw || w <= 0 || alpha <= 0) return w;
    mtl_->u.mode = 2;
    mtl_->cur_font = mtl_->label_tex;
    const auto pass = [&](float dx, float dy, uint32_t argb) {
        argb_to_float4((argb & 0x00FFFFFFu) | uint32_t(float(argb >> 24) * std::clamp(alpha, 0.0f, 1.0f)) << 24,
                       mtl_->u.color);
        float pen = x;
        for (uint32_t cp : cps) {
            const LabelGlyph* lg = get_label_glyph(cp);
            if (!lg) continue;
            const HdAtlasGlyph& g = lg->g;
            if (!g.empty)
                mtl_->draw_quad(width_, height_,
                                {pen + float(g.xoff) * k + dx, y + cap + float(g.yoff) * k + dy, float(g.w) * k, float(g.h) * k},
                                g.u0, g.v0, g.u1, g.v1, 0.0f, over_, over_bend_);
            pen += lg->advance * k;
        }
    };
    if ((outline >> 24) && outline_px > 0) {
        const float o = outline_px, d = outline_px * 0.7071f;
        const float offs[8][2] = {{o, 0}, {-o, 0}, {0, o}, {0, -o}, {d, d}, {-d, d}, {d, -d}, {-d, -d}};
        for (const auto& f : offs) pass(f[0], f[1], outline);
    }
    pass(0, 0, fill);
    if ((fill_top >> 24) && fill_top != fill) {
        const int h = std::max(0, int(std::lround(y + cap * 0.5f)));
        mtl_->apply_scissor(width_, height_, true, 0, 0, width_, h);
        pass(0, 0, fill_top);
        mtl_->apply_scissor(width_, height_, false, 0, 0, 0, 0);
    }
    return w;
}

const GlPresenter::HdAtlasGlyph* GlPresenter::ui_glyph(uint32_t codepoint, int px) {
    if (!mtl_) return nullptr;
    const uint64_t key = (uint64_t(px) << 32) | codepoint;
    if (auto it = ui_glyphs_.find(key); it != ui_glyphs_.end()) return &it->second;
    const stbtt_fontinfo* font = game::ui_font_info();
    if (!font) return nullptr;
    if (!mtl_->ui_font_tex) mtl_->ui_font_tex = mtl_->make_r8_atlas(kUiAtlasSize);
    const float scale = ui_font_scale(font, float(px));
    int w = 0, h = 0, xoff = 0, yoff = 0;
    unsigned char* bmp = (px & kCrisp) ? crisp_bitmap(font, px & ~kCrisp, codepoint, &w, &h, &xoff, &yoff)
                         : icons::is_icon(codepoint)
                             ? icons::bitmap(codepoint, ui_cap_height(font, float(px)), &w, &h, &xoff, &yoff)
                             : stbtt_GetCodepointBitmap(font, scale, scale, int(codepoint), &w, &h, &xoff, &yoff);
    HdAtlasGlyph g;
    g.w = w, g.h = h, g.xoff = xoff, g.yoff = yoff;
    if (bmp && w > 0 && h > 0) {
        if (ui_pen_x_ + w + 1 > kUiAtlasSize) ui_pen_x_ = 1, ui_pen_y_ += ui_row_h_ + 1, ui_row_h_ = 0;
        if (ui_pen_y_ + h + 1 > kUiAtlasSize) {
            ui_glyphs_.clear();
            ui_pen_x_ = ui_pen_y_ = 1, ui_row_h_ = 0;
        }
        [mtl_->ui_font_tex replaceRegion:MTLRegionMake2D(NSUInteger(ui_pen_x_), NSUInteger(ui_pen_y_),
                                                         NSUInteger(w), NSUInteger(h))
                             mipmapLevel:0
                               withBytes:bmp
                             bytesPerRow:NSUInteger(w)];
        const float inv = 1.0f / float(kUiAtlasSize);
        g.u0 = float(ui_pen_x_) * inv, g.v0 = float(ui_pen_y_) * inv;
        g.u1 = float(ui_pen_x_ + w) * inv, g.v1 = float(ui_pen_y_ + h) * inv;
        g.empty = false;
        ui_pen_x_ += w + 1;
        ui_row_h_ = std::max(ui_row_h_, h);
    }
    if (bmp) stbtt_FreeBitmap(bmp, nullptr);
    return &ui_glyphs_.emplace(key, g).first->second;
}

float GlPresenter::sharp_label(float x, float cy, float cap, const std::string& s, uint32_t fill, uint32_t outline,
                               float outline_px, bool draw) {
    const stbtt_fontinfo* font = game::ui_font_info();
    if (!font || !mtl_) return 0;
    const std::vector<uint32_t> cps = utf8_to_codepoints(s);
    const int rows = (cps.size() == 1 && icons::is_icon(cps[0])) ? std::max(1, int(std::lround(cap))) : crisp_cap(font, cap);
    const float left = std::round(x), baseline = std::round(cy - float(rows) / 2) + float(rows);
    const auto pass = [&](float dx, float dy, uint32_t argb, bool show) {
        float pen = 0;
        for (size_t i = 0; i < cps.size(); i++) {
            const HdAtlasGlyph* g = show ? ui_glyph(cps[i], rows | kCrisp) : nullptr;
            if (g && !g->empty) {
                mtl_->u.mode = 2;
                argb_to_float4(argb, mtl_->u.color);
                mtl_->cur_font = mtl_->ui_font_tex;
                mtl_->draw_quad(width_, height_,
                                {left + std::round(pen) + float(g->xoff) + dx, baseline + float(g->yoff) + dy,
                                 float(g->w), float(g->h)},
                                g->u0, g->v0, g->u1, g->v1, 0.0f, over_, over_bend_);
            }
            pen += crisp_advance(font, rows, cps[i], i + 1 < cps.size() ? cps[i + 1] : 0);
        }
        return pen;
    };
    if (!draw) return pass(0, 0, 0, false);
    if (const float o = std::round(outline_px); (outline >> 24) && o > 0) {
        const float d = std::max(1.0f, std::round(o * 0.7071f));
        const float offs[8][2] = {{o, 0}, {-o, 0}, {0, o}, {0, -o}, {d, d}, {-d, d}, {d, -d}, {-d, -d}};
        for (const auto& f : offs) pass(f[0], f[1], outline, true);
    }
    return pass(0, 0, fill, true);
}

void GlPresenter::round_box(const Rect& r, float radius, uint32_t argb) {
    round_rect(r, radius, argb, 0.0f);
}

float GlPresenter::text(float x, float y, float size, const std::string& s, uint32_t argb) {
    if (!mtl_) return 0;
    float cx = x;
    for (size_t i = 0; i < s.size(); i++) {
        if (const std::string icon = s.substr(i, 3); icons::starts_with_icon(icon)) {
            const float cap = size * 1.6f / icons::kTimesCapital, w = label(0, 0, cap, icon, 0, 0, 0, 0, 1, false);
            label(cx + (icons::kCells * size - w) / 2, y + (size - cap) / 2, cap, icon, argb);
            cx += icons::kCells * size;
            i += 2;
            continue;
        }
        const unsigned char b0 = static_cast<unsigned char>(s[i]);
        uint32_t cp = b0;
        if (b0 >= 0xC0) {
            if ((b0 & 0xE0) == 0xC0 && i + 1 < s.size() && (static_cast<unsigned char>(s[i + 1]) & 0xC0) == 0x80) {
                cp = ((b0 & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
                i += 1;
            } else {
                while (i + 1 < s.size() && (static_cast<unsigned char>(s[i + 1]) & 0xC0) == 0x80) i++;
                cp = '?';
            }
        }
        const unsigned char c = (cp < 128 || (cp >= 0xA0 && cp <= 0xFF)) ? static_cast<unsigned char>(cp) : '?';
        const float u0 = float(c % 16) * 8.0f / 128.0f, v0 = float(c / 16) * 8.0f / 128.0f;
        mtl_->u.mode = 2;
        argb_to_float4(argb, mtl_->u.color);
        mtl_->cur_font = mtl_->font_tex;
        mtl_->draw_quad(width_, height_, {cx, y, size, size}, u0, v0, u0 + 8.0f / 128.0f, v0 + 8.0f / 128.0f,
                        0.0f, over_, over_bend_);
        cx += size;
    }
    return cx - x;
}

void GlPresenter::round_rect(const Rect& where, float radius, uint32_t argb, float border) {
    if (!mtl_ || where.w <= 0 || where.h <= 0) return;
    mtl_->u.mode = 3;
    argb_to_float4(argb, mtl_->u.color);
    mtl_->u.rect[0] = where.x;
    mtl_->u.rect[1] = where.y;
    mtl_->u.rect[2] = where.w;
    mtl_->u.rect[3] = where.h;
    mtl_->u.radius = std::clamp(radius, 0.0f, std::min(where.w, where.h) * 0.5f);
    mtl_->u.border = border;
    mtl_->draw_quad(width_, height_, where, 0, 0, 0, 0, 0.0f, {}, 0.0f);
}

void GlPresenter::triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t argb) {
    if (!mtl_) return;
    id<MTLRenderCommandEncoder> e = mtl_->ensure_encoder(width_, height_);
    if (!e) return;
    mtl_->u.mode = 1;
    mtl_->u.view[0] = float(width_);
    mtl_->u.view[1] = float(height_);
    argb_to_float4(argb, mtl_->u.color);
    const float v[12] = {x0, y0, 0, 0, x1, y1, 0, 0, x2, y2, 0, 0};
    const size_t off = mtl_->write_verts(v, 3);
    [e setRenderPipelineState:mtl_->pipe_blend];
    [e setVertexBuffer:mtl_->vbuf[mtl_->ring_idx] offset:off atIndex:0];
    [e setVertexBytes:&mtl_->u length:sizeof(mtl_->u) atIndex:1];
    [e setFragmentBytes:&mtl_->u length:sizeof(mtl_->u) atIndex:1];
    [e setFragmentTexture:mtl_->dummy_array atIndex:0];
    [e setFragmentTexture:mtl_->dummy_2d atIndex:1];
    [e setFragmentTexture:mtl_->dummy_2d atIndex:2];
    [e setFragmentSamplerState:mtl_->smp_nearest atIndex:0];
    [e setFragmentSamplerState:mtl_->smp_linear atIndex:1];
    [e setFragmentSamplerState:mtl_->smp_nearest atIndex:2];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
}

void GlPresenter::clip(const Rect* where) {
    if (!mtl_) return;
    if (!where) {
        mtl_->apply_scissor(width_, height_, false, 0, 0, 0, 0);
        return;
    }
    const int x0 = std::max(0, int(std::floor(where->x)));
    const int x1 = std::min(width_, int(std::ceil(where->x + where->w)));
    const int y0 = std::max(0, int(std::floor(where->y + shift_)));
    const int y1 = std::min(height_, int(std::ceil(where->y + shift_ + where->h)));
    mtl_->apply_scissor(width_, height_, true, x0, y0, x1 - x0, y1 - y0);
}

float GlPresenter::ui_text(float x, float cy, float px, const std::string& s, uint32_t argb, int align) {
    const float width = ui_text_width(px, s);
    if (align == 1) x -= width / 2;
    else if (align == 2) x -= width;
    const stbtt_fontinfo* font = game::ui_font_info();
    if (!font) {
        const float size = px * kUiFallbackScale;
        text(std::round(x), std::round(cy - size / 2), size, s, argb);
        return width;
    }
    if (!mtl_) return width;
    const int ipx = ui_font_px(px);
    const float scale = ui_font_scale(font, float(ipx));
    const float baseline = std::round(cy + ui_cap_height(font, float(ipx)) / 2);
    float pen = x;
    uint32_t prev = 0;
    for (uint32_t c : utf8_to_codepoints(s)) {
        if (prev) pen += float(stbtt_GetCodepointKernAdvance(font, int(prev), int(c))) * scale;
        const HdAtlasGlyph* g = ui_glyph(c, ipx);
        if (g && !g->empty) {
            mtl_->u.mode = 2;
            argb_to_float4(argb, mtl_->u.color);
            mtl_->cur_font = mtl_->ui_font_tex;
            mtl_->draw_quad(width_, height_, {std::round(pen) + float(g->xoff), baseline + float(g->yoff),
                                              float(g->w), float(g->h)},
                            g->u0, g->v0, g->u1, g->v1, 0.0f, over_, over_bend_);
        }
        pen += ui_advance(font, float(ipx), c);
        prev = c;
    }
    return width;
}

void GlPresenter::set_ui_image(int slot, int w, int h, const uint32_t* argb, bool smooth, UiImageLook look) {
    if (!mtl_ || slot < 0 || slot >= kUiImages) return;
    ui_image_w_[slot] = (w > 0 && h > 0 && argb) ? w : 0;
    ui_image_tex_[slot] = ui_image_w_[slot] ? 1 : 0;
    ui_image_smooth_[slot] = smooth;
    ui_image_look_[slot] = look;
    if (!argb || w <= 0 || h <= 0) {
        mtl_->ui_image_tex[slot] = nil;
        return;
    }
    const uint32_t* src = argb;
    std::vector<uint32_t> premul;
    if (look == UiImageLook::kDrawing) {
        const size_t n = size_t(w) * size_t(h);
        premul.resize(n);
        for (size_t i = 0; i < n; i++) {
            const uint32_t p = argb[i];
            const uint32_t a = p >> 24;
            const uint32_t r = (((p >> 16) & 0xFFu) * a + 127u) / 255u;
            const uint32_t g = (((p >> 8) & 0xFFu) * a + 127u) / 255u;
            const uint32_t b = ((p & 0xFFu) * a + 127u) / 255u;
            premul[i] = (a << 24) | (r << 16) | (g << 8) | b;
        }
        src = premul.data();
    }
    id<MTLTexture> t = mtl::make_texture_2d(w, h, MTLPixelFormatBGRA8Unorm, MTLTextureUsageShaderRead,
                                            MTLStorageModeShared);
    [t replaceRegion:MTLRegionMake2D(0, 0, NSUInteger(w), NSUInteger(h))
         mipmapLevel:0
           withBytes:src
         bytesPerRow:NSUInteger(w) * 4];
    mtl_->ui_image_tex[slot] = t;
}

void GlPresenter::ui_image(int slot, const Rect& where, float alpha) {
    if (!mtl_ || slot < 0 || slot >= kUiImages || !mtl_->ui_image_tex[slot]) return;
    mtl_->cur_image = mtl_->ui_image_tex[slot];
    const bool linear = ui_image_smooth_[slot] || where.w < float(ui_image_w_[slot]) - 0.5f;
    mtl_->cur_image_smp = linear ? mtl_->smp_linear : mtl_->smp_nearest;
    mtl_->u.mode = 4;
    argb_to_float4((uint32_t(std::clamp(alpha, 0.0f, 1.0f) * 255.0f) << 24) | 0xFFFFFFu, mtl_->u.color);
    mtl_->draw_quad(width_, height_, where, 0, 0, 1, 1, 0.0f, over_, over_bend_);
}

void GlPresenter::ui_image_part(int slot, const Rect& where, float u0, float v0, float u1, float v1, float alpha, float angle) {
    if (!mtl_ || slot < 0 || slot >= kUiImages || !mtl_->ui_image_tex[slot]) return;
    mtl_->cur_image = mtl_->ui_image_tex[slot];
    const float times = where.w / std::max(1.0f, (u1 - u0) * float(ui_image_w_[slot]));
    const bool sharp = !ui_image_smooth_[slot] && times > 0.99f && std::abs(times - std::round(times)) < 0.01f;
    mtl_->cur_image_smp = sharp ? mtl_->smp_nearest : mtl_->smp_linear;
    mtl_->u.mode = ui_image_look_[slot] == UiImageLook::kPixels ? 10 : ui_image_look_[slot] == UiImageLook::kDrawing ? 11 : 4;
    argb_to_float4((uint32_t(std::clamp(alpha, 0.0f, 1.0f) * 255.0f) << 24) | 0xFFFFFFu, mtl_->u.color);
    mtl_->draw_quad(width_, height_, where, u0, v0, u1, v1, angle, over_, over_bend_);
}


}  // namespace ntr
