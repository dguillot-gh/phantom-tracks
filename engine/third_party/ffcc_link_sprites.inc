// Link's clothes on the 2D sprites that show him (his head on the maps, his clothes in ST's Collection): their greens in the chosen colour, in the
// picture the DS's pixels are drawn from and in our own drawings of him (ffcc_hd_sprites.inc). Which sprites, and the
// colours: ntr/link_sprites.hpp. Spliced into GPU2D_OpenGL.cpp. Original (0): nothing here runs.
extern int FfccLinkCostume;
const ntr::LinkSprites* FfccLinkSprites = nullptr;
namespace ffcc_link
{
static int choice() { return FfccLinkSprites ? FfccLinkCostume : 0; }

// The colour was switched: this engine's sprites are to be looked at again (on a still screen nothing else would).
static bool switched(int engine)
{
    static int was[2] = {};
    const bool again = was[engine] != choice();
    was[engine] = choice();
    return again;
}

static void recolour(u32* pixels, int w, int h)
{
    if (const int c = choice()) FfccLinkSprites->recolour(pixels, w, h, c);
}

// Our drawing of a sprite is found by its colours too: not for Link in another colour.
static bool coloured(u32 id) { return choice() && FfccLinkSprites->known(id); }

// After the DS's pixels of all sprites went to `tex` (each in its own 64 x 64 cell): Link's again.
template <class Oam>
static void sprites(const Oam* oam, int count, const u8* vram, u32 mask, const u16* pal, GLuint tex)
{
    if (!choice()) return;
    for (int i = 0; i < count; i++)
    {
        const auto& o = oam[i];
        if (o.Type > 1) continue;
        const int w = int(o.Size[0]), h = int(o.Size[1]);
        if (w != h || (w != 16 && w != 64)) continue; // (the sizes there are)
        static u32 px[64 * 64];
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                u32 id;
                if (o.Type == 0)
                {
                    const u32 b = vram[(o.TileOffset + (x >> 3) * 32 + (y >> 3) * o.TileStride + ((x & 7) >> 1) + ((y & 7) << 2)) & mask];
                    id = (x & 1) ? b >> 4 : b & 15;
                    px[y * w + x] = id ? pal[(o.PalOffset + id) & 255] | 0x10000u | id << 17 : 0;
                }
                else
                {
                    id = vram[(o.TileOffset + (x >> 3) * 64 + (y >> 3) * o.TileStride + (x & 7) + ((y & 7) << 3)) & mask];
                    px[y * w + x] = id ? pal[o.PalOffset * 256 + id] | 0x10000u | id << 17 : 0;
                }
            }
        if (!FfccLinkSprites->recolour(px, w, h, choice())) continue;
        for (int p = 0; p < w * h; p++)
        {
            u32& c = px[p];
            // (as 2DSpritePreFS gives them: two steps of 63 for each of 31, the green's half step from bit 15)
            const auto v = [](u32 six) { return (six * 255 + 31) / 63; };
            c = (c >> 16) ? v((c & 31) * 2) | v((c >> 5 & 31) * 2 + (c >> 15 & 1)) << 8 | v((c >> 10 & 31) * 2) << 16 | 0xFF000000u : 0;
        }
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexSubImage2D(GL_TEXTURE_2D, 0, (i & 15) * 64, (i >> 4) * 64, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    }
}

// Our drawings of Link on the sheet `art`, in the chosen colour; `done`: the one they have now (0 as they were drawn).
static void sheet(GLuint art, const ntr::HdArtSheet* of, int& done)
{
    if (!art || !of || !FfccLinkSprites || done == choice()) return;
    done = choice();
    std::vector<u32> t;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, art);
    bool any = false;
    for (int i = 0; i < of->count; i++)
    {
        const ntr::HdArtPiece& a = of->pieces[i];
        if (!FfccLinkSprites->known(a.id)) continue;
        const int w = a.w * of->up, h = a.h * of->up;
        t.resize(size_t(w) * h);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                const u32 c = of->rgba[size_t(a.y + y) * of->width + a.x + x];
                t[size_t(y) * w + x] = done ? FfccLinkSprites->texel(c, done) : c;
            }
        glTexSubImage2D(GL_TEXTURE_2D, 0, a.x, a.y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, t.data());
        any = true;
    }
    if (any) glGenerateMipmap(GL_TEXTURE_2D);
}
}
