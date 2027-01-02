// HD pictures: the 2D sprites (hearts, item boxes, the menu bar, title cards, map icons) as our own drawings (FfccHdArt,
// by the sprite's pixel numbers). A picture without a drawing keeps the DS's own pixels, sharp: it is never smoothed.
// Spliced into GPU2D_OpenGL.cpp. Off: nothing here runs.
// The games' letters (one ink in three strengths on nothing: is_text) are redrawn as ink at four times their size, on the
// GPU, once for each picture, and kept in an atlas by what it looks like (its pixels in their colours, and those of the
// sprites that touch it: a word is often made of several sprites, and the seams must not show).
int FfccHdSprites = 0; // ntr::VideoSettings::hd_sprites
const ntr::HdArtSheet* FfccHdArt = nullptr;
namespace ffcc_hd
{
constexpr int kUp = 4, kMargin = 4, kCell = 64 + 2 * kMargin, kGridX = 8, kGridY = 4;
constexpr int kAtlasW = 4096, kAtlasH = 2048, kHalf = kAtlasW / 2;
// The atlas's left half holds 128 pictures of up to 32 x 32 pixels, its right half 32 larger ones.
constexpr int kSmall = 128, kLarge = 32, kSlots = kSmall + kLarge;

struct Slot { u64 key = 0; u32 used = 0; };
struct Job { int sprite, slot; };
static Slot slots[kSlots];
static u32 now = 1, seen[2] = {};       // a count of the sprite tables looked at, and each engine's last
static int slot_of[2][128];             // each engine's sprites: their slot, -1 the DS's pixels
static GLuint atlas = 0, stage = 0, fbo = 0, vao = 0, ink = 0;
static bool failed = false;
// How many of the DS's pixels each engine may still enlarge in this frame. A scene can bring a hundred new pictures at
// once: all in one frame took a phone two seconds, and Android takes the picture away from a game that takes that long.
// The rest look as on the DS until their turn, a few frames later.
constexpr int kPerFrame = 4096; // (one of the largest pictures)
static int left[2] = {kPerFrame, kPerFrame};
static bool more[2] = {};
static GLuint art = 0;
static const ntr::HdArtSheet* art_of = nullptr;
static int art_at[2][128];              // each engine's sprites: their piece of FfccHdArt, -1 none
static u32 pixels[128][64 * 64];        // each sprite's colours (bit 16: solid, 17-24: its number in the palette)

#if defined(__ANDROID__) || defined(NTR_GLES_SHADERS)
#define FFCC_HD_HEAD "#version 320 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n"
#else
#define FFCC_HD_HEAD "#version 140\n"
#endif
static const char* const kVS = FFCC_HD_HEAD R"(
void main()
{
    vec2 p = vec2(float((gl_VertexID & 1) * 4 - 1), float((gl_VertexID >> 1) * 4 - 1));
    gl_Position = vec4(p, 0.0, 1.0);
}
)";
// Letters: how much ink there is at a point, from the DS pixels round it (Catmull-Rom), and a clean edge where it is half.
static const char* const kInkFS = FFCC_HD_HEAD R"(
uniform sampler2D uTex; // (the DS pixels: the ink's colour, and in alpha how strong it is)
uniform ivec2 uFrom;    // (the picture's first texel, enlarged, less its first in the atlas)
out vec4 oColor;
vec4 W(float t)
{
    return 0.5 * vec4(((2.0 - t) * t - 1.0) * t, (3.0 * t - 5.0) * t * t + 2.0, ((4.0 - 3.0 * t) * t + 1.0) * t, (t - 1.0) * t * t);
}
void main()
{
    vec2 at = (gl_FragCoord.xy + vec2(uFrom)) * 0.25 - 0.5, base = floor(at);
    vec4 wx = W(at.x - base.x), wy = W(at.y - base.y);
    float ink = 0.0, all = 0.0;
    vec3 col = vec3(0.0);
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
        {
            vec4 c = texelFetch(uTex, ivec2(base) + ivec2(x - 1, y - 1), 0);
            float w = wx[x] * wy[y], near = max(w, 0.0) * c.a;
            ink += c.a * w;
            col += c.rgb * near;
            all += near;
        }
    float a = smoothstep(0.30, 0.62, ink);
    oColor = all > 0.0 ? vec4(col / all * a, a) : vec4(0.0);
}
)";

static void slot_at(int s, int& x, int& y)
{
    if (s < kSmall) x = (s % 16) * 128, y = (s / 16) * 128;
    else s -= kSmall, x = kHalf + (s % 8) * 256, y = (s / 8) * 256;
}

static void forget(bool names_valid)
{
    if (names_valid && art) glDeleteTextures(1, &art);
    art = 0;
    art_of = nullptr;
    for (auto& e : art_at) for (int& s : e) s = -1;
    if (names_valid && atlas)
    {
        glDeleteTextures(1, &atlas);
        glDeleteTextures(1, &stage);
        glDeleteFramebuffers(1, &fbo);
        glDeleteVertexArrays(1, &vao);
        glDeleteProgram(ink);
    }
    atlas = stage = fbo = vao = ink = 0;
    failed = false;
    for (auto& s : slots) s = {};
    for (auto& e : slot_of) for (int& s : e) s = -1;
}

static bool start()
{
    if (atlas) return true;
    if (failed) return false;
    if (!OpenGL::CompileVertexFragmentProgram(ink, kVS, kInkFS, "HdSpriteInk", {}, {{"oColor", 0}}))
    {
        failed = true; // (the DS's pixels, as without)
        return false;
    }
    glUseProgram(ink);
    glUniform1i(glGetUniformLocation(ink, "uTex"), 0);
    glGenVertexArrays(1, &vao);
    glGenTextures(1, &atlas);
    glGenTextures(1, &stage);
    glGenFramebuffers(1, &fbo);
    glActiveTexture(GL_TEXTURE0);
    for (const bool big : {false, true})
    {
        glBindTexture(GL_TEXTURE_2D, big ? atlas : stage);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, big ? kAtlasW : kCell * kGridX, big ? kAtlasH : kCell * kGridY, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, big ? GL_LINEAR : GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, big ? GL_LINEAR : GL_NEAREST);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, atlas, 0);
    const GLenum att = GL_COLOR_ATTACHMENT0;
    glDrawBuffers(1, &att);
    return true;
}

// The jobs' pictures, enlarged into their slots. `cells`: each one's DS pixels with a margin round them.
static void draw(const std::vector<Job>& jobs, const std::vector<u32>& cells, const int (*size)[2])
{
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_FALSE);
    glBindVertexArray(vao);
    glActiveTexture(GL_TEXTURE0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    glUseProgram(ink);
    const GLint from = glGetUniformLocation(ink, "uFrom");
    for (size_t at = 0; at < jobs.size(); at += kGridX * kGridY)
    {
        const int n = int(std::min(jobs.size() - at, size_t(kGridX * kGridY)));
        glBindTexture(GL_TEXTURE_2D, stage);
        for (int k = 0; k < n; k++)
            glTexSubImage2D(GL_TEXTURE_2D, 0, (k % kGridX) * kCell, (k / kGridX) * kCell, kCell, kCell, GL_RGBA, GL_UNSIGNED_BYTE,
                            &cells[(at + k) * kCell * kCell]);
        for (int k = 0; k < n; k++)
        {
            const Job& j = jobs[at + k];
            int x, y;
            slot_at(j.slot, x, y);
            glViewport(x, y, size[j.sprite][0] * kUp, size[j.sprite][1] * kUp);
            glUniform2i(from, ((k % kGridX) * kCell + kMargin) * kUp - x, ((k / kGridX) * kCell + kMargin) * kUp - y);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
    }
}

// Our drawings' sheet, with its smaller sizes: a window can be as small as the DS's own.
static void load_art()
{
    static int clothes = 0; // (Link's on the sheet)
    if (art_of == FfccHdArt) { ffcc_link::sheet(art, art_of, clothes); return; }
    if (art) glDeleteTextures(1, &art);
    art = 0;
    art_of = FfccHdArt;
    if (!art_of) return;
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &art);
    glBindTexture(GL_TEXTURE_2D, art);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, art_of->width, art_of->height, 0, GL_RGBA, GL_UNSIGNED_BYTE, art_of->rgba);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    clothes = 0;
    ffcc_link::sheet(art, art_of, clothes);
}

// The piece drawn for these pixels: the same numbers, in about the same colours (some pictures differ by those alone).
static int art_piece(const u32* p, int w, int h)
{
    if (!art) return -1;
    u32 f = 2166136261u, n = 0;
    s32 mean[3] = {};
    for (int i = 0; i < w * h; i++)
    {
        f = (f ^ (p[i] >> 17)) * 16777619u;
        if (!(p[i] >> 16)) continue;
        n++;
        for (int k = 0; k < 3; k++) mean[k] += s32(p[i] >> (5 * k) & 31) * 8;
    }
    f = ((f ^ u32(w)) * 16777619u ^ u32(h)) * 16777619u;
    int best = -1, off = 40;
    for (int i = 0; i < art_of->count && n; i++)
    {
        const ntr::HdArtPiece& a = art_of->pieces[i];
        if (a.id != f || a.w != w || a.h != h) continue;
        int d = 0;
        for (int k = 0; k < 3; k++) d += std::abs(mean[k] / s32(n) - a.mean[k]);
        if (ffcc_link::coloured(f)) d = 0;
        if (d < off) off = d, best = i;
    }
    return best;
}

static u32 rgba(u32 c)
{
    if (!(c >> 16)) return 0;
    // (as 2DSpritePreFS gives them: two steps of 63 for each of 31, the green's half step from bit 15)
    const auto v = [](u32 six) { return (six * 255 + 31) / 63; };
    return v((c & 31) * 2) | v((c >> 5 & 31) * 2 + (c >> 15 & 1)) << 8 | v((c >> 10 & 31) * 2) << 16 | 0xFF000000u;
}

// The games' letters: an ink's three strengths side by side in the palette, a third of it, two thirds and all of it on
// white. `to`: for each number of the 16 in use, the ink's colour and in the top byte its strength. False: no letters.
static bool is_text(const u32* p, int count, const u16* pal, u32 to[16])
{
    u32 used = 0;
    int solid = 0, any = 0;
    for (int i = 0; i < count; i++)
        if (p[i] >> 16) used |= 1u << (p[i] >> 17 & 15), any++;
    if (!used) return false;
    for (int id = 1; id < 16; id++)
    {
        if (!(used >> id & 1)) continue;
        bool found = false;
        for (int k = 0; k < 3 && !found; k++)
        {
            const int base = id - k;
            if (base < 1 || base > 13) continue;
            int deep = 0;
            bool ok = true;
            for (int s = 0; s < 15 && ok; s += 5)
            {
                const int a = pal[base] >> s & 31, b = pal[base + 1] >> s & 31, c = pal[base + 2] >> s & 31;
                ok = a >= b && b >= c && std::abs((a - b) - (b - c)) <= 2 && 2 * a - b >= 22;
                deep += a - c;
            }
            if (!ok || deep < 20) continue;
            found = true;
            to[id] = (rgba(pal[base + 2] | 0x10000u) & 0xFFFFFFu) | u32(85 * (k + 1)) << 24;
        }
        if (!found) return false;
    }
    for (int i = 0; i < count; i++)
        if (p[i] >> 16 && to[p[i] >> 17 & 15] >> 24 == 255) solid++;
    return any * 2 < count && solid * 3 < count; // (strokes, not a filled shape)
}

// The sprites of a new sprite table: each one's drawing or, for letters, its slot, and those not seen before enlarged.
// (Not the ones that are a window's shape, or that the game shows as mosaic: `mosaic`, its blocks are larger than a
// pixel. ST marks its hearts for a mosaic it does not switch on.)
template <class Oam>
static void sprites(int engine, const Oam* oam, int count, const u8* vram, u32 mask, const u16* pal, bool mosaic)
{
    int* const slot = slot_of[engine];
    for (int i = 0; i < 128; i++) slot[i] = art_at[engine][i] = -1;
    if (!start()) return;
    load_art();
    now++;
    seen[engine] = now;
    more[engine] = false;
    static u64 key[128];
    static bool ok[128];
    static int size[128][2];
    static bool text[128];
    static u32 inks[128][16];
    for (int i = 0; i < count; i++)
    {
        const auto& o = oam[i];
        const int w = size[i][0] = int(o.Size[0]), h = size[i][1] = int(o.Size[1]);
        ok[i] = o.Type <= 2 && o.OBJMode != 2 && !(o.Mosaic && mosaic);
        if (!ok[i]) continue;
        u32* out = pixels[i];
        u32 any = 0;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                u32 c;
                if (o.Type == 0)
                {
                    const u32 b = vram[(o.TileOffset + (x >> 3) * 32 + (y >> 3) * o.TileStride + ((x & 7) >> 1) + ((y & 7) << 2)) & mask];
                    const u32 id = (x & 1) ? b >> 4 : b & 15;
                    c = id ? pal[(o.PalOffset + id) & 255] | 0x10000u | id << 17 : 0;
                }
                else if (o.Type == 1)
                {
                    const u32 id = vram[(o.TileOffset + (x >> 3) * 64 + (y >> 3) * o.TileStride + (x & 7) + ((y & 7) << 3)) & mask];
                    c = id ? pal[o.PalOffset * 256 + id] | 0x10000u | id << 17 : 0;
                }
                else
                {
                    const u32 at = o.TileOffset + x * 2 + y * o.TileStride;
                    c = vram[at & mask] | vram[(at + 1) & mask] << 8;
                    c = (c & 0x8000) ? (c & 0x7FFF) | 0x10000u : 0;
                }
                out[y * w + x] = c;
                any |= c;
            }
        ok[i] = any != 0;
        ffcc_link::recolour(out, w, h);
        text[i] = ok[i] && o.Type == 0 && is_text(out, w * h, &pal[o.PalOffset & 255], inks[i]);
        if (ok[i]) key[i] = XXH3_64bits_withSeed(out, size_t(w * h) * 4, u64(w) << 8 | u64(h));
    }

    static std::vector<Job> jobs;
    static std::vector<u32> cells;
    jobs.clear();
    cells.clear();
    for (int i = 0; i < count; i++)
    {
        if (!ok[i]) continue;
        const auto& o = oam[i];
        if ((art_at[engine][i] = art_piece(pixels[i], size[i][0], size[i][1])) >= 0) continue;
        if (!text[i]) continue; // (no drawing of it: the DS's own pixels)
        const int w = size[i][0], h = size[i][1], x0 = int(o.Position[0]), y0 = int(o.Position[1]);
        const bool turned = int(o.Rotscale) != -1;
        // The sprites that touch it, whose pixels its edges go on in; at the screen's side, its own last ones.
        int near[8], nears = 0;
        u64 k = key[i];
        const auto add = [&](u64 v) { k = (k ^ v) * 0x9E3779B97F4A7C15ull, k ^= k >> 29; };
        const bool cut_l = !turned && x0 <= 0, cut_r = !turned && x0 + w >= 256, cut_t = !turned && y0 <= 0, cut_b = !turned && y0 + h >= 192;
        add(u64(cut_l) | u64(cut_r) << 1 | u64(cut_t) << 2 | u64(cut_b) << 3 | u64(!turned && o.Flip[0]) << 4 | u64(!turned && o.Flip[1]) << 5);
        for (int j = 0; j < count && nears < 8 && !turned; j++)
        {
            const auto& q = oam[j];
            if (j == i || !ok[j] || int(q.Rotscale) != -1 || q.BGPrio != o.BGPrio || q.OBJMode != o.OBJMode) continue;
            const int dx = int(q.Position[0]) - x0, dy = int(q.Position[1]) - y0;
            if (dx > w || dy > h || dx + size[j][0] < 0 || dy + size[j][1] < 0) continue;               // (apart)
            if (dx < w && dy < h && dx + size[j][0] > 0 && dy + size[j][1] > 0) continue;               // (one over the other)
            near[nears++] = j;
            add(key[j]);
            add(u64(u32(dx)) << 32 | u64(u32(dy)) << 8 | u64(!!q.Flip[0]) << 1 | u64(!!q.Flip[1]));
        }

        const bool large = w > 32 || h > 32;
        const int from = large ? kSmall : 0, to = large ? kSlots : kSmall;
        int best = -1;
        bool have = false;
        for (int s = from; s < to; s++)
        {
            if (slots[s].key == k && slots[s].used) { best = s, have = true; break; }
            // (not one that a sprite on either screen shows)
            if (slots[s].used && (slots[s].used == seen[0] || slots[s].used == seen[1])) continue;
            if (best < 0 || slots[s].used < slots[best].used) best = s;
        }
        if (best < 0) continue; // (all in use: this one stays as the DS has it)
        if (!have)
        {
            const int cost = w * h / 4;
            if (cost > left[engine]) { more[engine] = true; continue; }
            left[engine] -= cost;
        }
        slots[best].used = now;
        slot[i] = best;
        if (have) continue;
        slots[best].key = k;
        jobs.push_back({i, best});

        const size_t base = cells.size();
        cells.resize(base + kCell * kCell);
        for (int v = -kMargin; v < kCell - kMargin; v++)
            for (int u = -kMargin; u < kCell - kMargin; u++)
            {
                u32 c = 0;
                int of = i; // (the sprite it is a pixel of)
                if (u >= 0 && v >= 0 && u < w && v < h) c = pixels[i][v * w + u];
                else if (u < w + kMargin && v < h + kMargin && !turned)
                {
                    // (where that is on the screen)
                    const int sx = o.Flip[0] ? w - 1 - u : u, sy = o.Flip[1] ? h - 1 - v : v;
                    bool hit = false;
                    for (int n = 0; n < nears && !c; n++)
                    {
                        const auto& q = oam[near[n]];
                        const int qw = size[near[n]][0], qh = size[near[n]][1];
                        int tx = x0 + sx - int(q.Position[0]), ty = y0 + sy - int(q.Position[1]);
                        if (tx < 0 || ty < 0 || tx >= qw || ty >= qh) continue;
                        if (q.Flip[0]) tx = qw - 1 - tx;
                        if (q.Flip[1]) ty = qh - 1 - ty;
                        hit = true;
                        c = pixels[near[n]][ty * qw + tx];
                        of = near[n];
                    }
                    if (!hit && ((sx < 0 && cut_l) || (sx >= w && cut_r) || (sy < 0 && cut_t) || (sy >= h && cut_b)))
                        c = pixels[i][std::clamp(v, 0, h - 1) * w + std::clamp(u, 0, w - 1)];
                }
                u32& cell = cells[base + (v + kMargin) * kCell + u + kMargin];
                cell = c >> 16 && text[of] ? inks[of][c >> 17 & 15] : 0;
            }
    }
    if (!jobs.empty()) draw(jobs, cells, size);
}

// A frame is over. True: pictures are left to enlarge, so the sprites are to be looked at again (or the setting was
// switched: on a still screen nothing else would).
static bool next_frame(int engine)
{
    left[engine] = kPerFrame;
    static int was[2] = {};
    const bool again = (FfccHdSprites && more[engine]) || was[engine] != FfccHdSprites;
    was[engine] = FfccHdSprites;
    more[engine] = false;
    return again;
}

// For the sprite pass: the atlas on unit 3 and each sprite's place in it (its first texel + 1, x and y in one number;
// 0: the DS's pixels), or below 0 for our sheet on unit 4, the same way. Four to a vector: phones have little room for uniforms.
static void use(GLuint program, int engine)
{
    GLint at[128] = {};
    if (FfccHdSprites && atlas)
    {
        for (int i = 0; i < 128; i++)
        {
            if (art && art_at[engine][i] >= 0)
            {
                const ntr::HdArtPiece& a = art_of->pieces[art_at[engine][i]];
                at[i] = -((a.y << 16 | a.x) + 1);
            }
            if (slot_of[engine][i] < 0) continue;
            int x, y;
            slot_at(slot_of[engine][i], x, y);
            at[i] = (y << 16 | x) + 1;
        }
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_2D, atlas);
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D, art);
    }
    glUniform1i(glGetUniformLocation(program, "HdTex"), 3);
    glUniform1i(glGetUniformLocation(program, "HdArtTex"), 4);
    glUniform1f(glGetUniformLocation(program, "uHdArtUp"), art_of ? float(art_of->up) : 1.0f);
    glUniform4iv(glGetUniformLocation(program, "uHdAt"), 32, at);
    glUniform1i(glGetUniformLocation(program, "uHdSoft"), 0);
}

// After the sprites, which are solid or nothing on the DS: the edges of our pictures, as a share of their colour over the
// sprites behind them; over the backgrounds the compositor does it (flag 3). The colours are premultiplied from here on.
static int vertices = 0; // (those of the last sprite pass)
static void soft_edges(GLuint program, int engine)
{
    bool any = false;
    if (FfccHdSprites && vertices)
        for (int i = 0; i < 128 && !any; i++) any = slot_of[engine][i] >= 0 || art_at[engine][i] >= 0;
    if (!any) return;
    const GLint soft = glGetUniformLocation(program, "uHdSoft");
    glUniform1i(soft, 1);
    glDepthMask(GL_FALSE);
    glEnablei(GL_BLEND, 0);
    glDisablei(GL_BLEND, 1);
    glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLES, 0, vertices);
    glDisablei(GL_BLEND, 0);
    glDepthMask(GL_TRUE);
    glUniform1i(soft, 0);
}
}
