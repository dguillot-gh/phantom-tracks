// The adventure menu's pictures from the ROM (st_showcase_art.hpp).
#include "st_showcase_art.hpp"

#include <algorithm>
#include <cstdio>
#include <map>

#include "rom_art.hpp"
#include "texfilter.h"

namespace st::showcase {

namespace {

namespace ra = ntr::rom_art;

struct Recipe {
    const char* file;
    const char* stem;
    int cell;
    int id;
};

constexpr const char* kLand = "English/Screen/Layout/LandM.bin";
constexpr const char* kCollect = "English/Screen/Layout/CollectM.bin";
constexpr const char* kCmnM = "English/Screen/Layout/CmnM.bin";
constexpr const char* kCmnS = "English/Screen/Layout/CmnS.bin";
constexpr const char* kStamp = "English/Screen/Layout/StampM.bin";
constexpr const char* kFactory = "Screen/Layout/FactoryM.bin";
constexpr const char* kMaterial = "Screen/Layout/MaterialM.bin";
constexpr const char* kTrainMap = "Screen/Layout/TrainMap.bin";
constexpr const char* kCollectBg = "Screen/Bg/CollectBG.bin";

std::vector<Recipe> recipes() {
    std::vector<Recipe> r = {
        // the land screen's items (item_l: Whirlwind, Boomerang, Whip, Bow, Bow of Light, Bombs, Sand Wand)
        {kLand, "item_l", 0, kPicItem0 + 0}, {kLand, "item_l", 1, kPicItem0 + 1}, {kLand, "item_l", 2, kPicItem0 + 2},
        {kLand, "item_l", 3, kPicItem0 + 3}, {kLand, "item_l", 5, kPicItem0 + 4}, {kLand, "item_l", 6, kPicItem0 + 5},
        {kLand, "item_l", 4, kPicBowOfLight},
        {kLand, "landm", 8, kPicRedPotion}, {kLand, "landm", 9, kPicPurplePotion}, {kLand, "landm", 10, kPicYellowPotion},
        {kLand, "life", 0, kPicHeart},
        // the collection screen: the Spirit Flute, its five notes, a letter, the realms' Lokomo marks
        {kCollect, "collectm", 17, kPicFlute}, {kCollect, "collectm", 28, kPicLetter},
        {kStamp, "stampm", 0, kPicStampBook},
        {kCmnM, "rupy", 1, kPicRupee}, {kCmnS, "list", 24, kPicTear}, {kCmnS, "key", 0, kPicKey},
        // (the Rail Map's mark of Rabbit Haven, and a gold triangle, which is what a Force Gem is)
        {kTrainMap, "area", 31, kPicRabbit}, {kMaterial, "lbsp", 5, kPicForceGem},
        {kCmnM, "menu", 9, kPicTabCollection}, {kCmnM, "menu", 11, kPicTabMap}, {kCmnM, "menu", 7, kPicTabRailMap},
        {kCmnM, "menu", 5, kPicTabSave}, {kCmnS, "attention", 0, kPicCorners}, {kCmnM, "back", 0, kPicBack},
    };
    for (int i = 0; i < 5; i++) r.push_back({kCollect, "collectm", 23 + i, kPicNote0 + i});
    for (int i = 0; i < 5; i++) r.push_back({kCollect, "collectm", 18 + i, kPicRealm0 + i});
    // the Trading Post's treasures, in the list's order
    for (int i = 0; i < 16; i++) r.push_back({kFactory, "matelist", 1 + i, kPicTreasure0 + i});
    return r;
}

constexpr uint32_t kSchemeColors[kSchemes][3] = {
    {0xFF3A2414, 0xFF1E120A, 0xFFF6EAD0},  // cream on the dark panels
    {0xFF4A2E10, 0xFF24160A, 0xFFF4C860},  // gold
    {0xFF9C7C50, 0xFFC8A878, 0xFF3A2410},  // ink on parchment
    {0xFF3A2818, 0xFF24180E, 0xFF9C8466},  // faded
    {0xFF183A10, 0xFF0E200A, 0xFFB6E85A},  // the game's green
};

uint32_t silhouette_of(uint32_t p) { return (p >> 24) > 40 ? 0xA0201408u : 0u; }

// One background screen of an archive by its name, drawn with the archive's tiles and colours.
ntr::RomPicture screen_named(const std::vector<ra::NarcFile>& files, const std::string& name) {
    std::vector<ra::NarcFile> one;
    for (const ra::NarcFile& f : files)
        if (f.name == name) one.push_back(f);
    if (one.empty()) return {};
    for (const ra::NarcFile& f : files)
        if (f.name.find(".ncgr") != std::string::npos || f.name.find(".nclr") != std::string::npos) one.push_back(f);
    return ra::screen(one);
}

}  // namespace

void Art::build(std::span<const uint8_t> rom) {
    ok_ = false, missing_ = 0;
    std::vector<ntr::RomPicture> pics(kPics);
    std::map<std::string, std::vector<ra::NarcFile>> files;
    const auto archive = [&](const char* path) -> const std::vector<ra::NarcFile>& {
        auto it = files.find(path);
        if (it == files.end()) it = files.emplace(path, ra::narc(ra::nds_file(rom, path))).first;
        return it->second;
    };
    for (const Recipe& r : recipes()) pics[size_t(r.id)] = ra::cell(archive(r.file), r.stem, r.cell);
    // Frames and backgrounds: the Collection screen's (its cloth, fringe, panels and slots), the list's parchment, the
    // wood.
    {
        const auto& bg = archive(kCollectBg);
        const ntr::RomPicture cloth = screen_named(bg, "collectm3.nscr");
        pics[kPicCloth] = ra::crop(cloth, 0, 0, 256, 144);
        pics[kPicFringe] = ra::crop(cloth, 0, 164, 256, 28);
        const ntr::RomPicture panels = screen_named(bg, "collectm2.nscr");
        pics[kPicPanel] = ra::crop(panels, 64, 8, 129, 97);
        pics[kPicBanner] = ra::crop(panels, 16, 112, 225, 41);
        const ntr::RomPicture slots = screen_named(bg, "collects1.nscr");
        pics[kPicSlot] = ra::crop(slots, 204, 52, 32, 32);
        pics[kPicSlotOn] = ra::crop(slots, 164, 52, 32, 32);
        pics[kPicRealms] = ra::crop(screen_named(bg, "collectm1.nscr"), 76, 20, 104, 74);
        pics[kPicParchment] =
            ra::crop(screen_named(archive("Screen/Bg/ListBG.bin"), "lists2.nscr"), 0, 16, 256, 175);
        pics[kPicWood] = ra::crop(ra::screen(archive("Screen/Bg/BG_wood_bg.bin")), 0, 0, 128, 64);
    }
    for (const ntr::RomPicture& p : pics) missing_ += p.empty();
    const ra::RomFont font = ra::font(ra::nds_file(rom, "Font/DSZ2_msg.nftr"));
    if (!font.ok() || pics[kPicCloth].empty() || pics[kPicPanel].empty() || pics[kPicSlot].empty()) {
        std::fprintf(stderr, "adventure menu: the ROM's pictures are not there (%d missing, font %s)\n", missing_,
                     font.ok() ? "ok" : "missing");
        return;
    }
    font_h_ = font.cell_h;

    // Pack: pieces, their silhouettes (the icons only), then the font in each scheme. Shelves 1024 wide.
    constexpr int kW = 1024, kGap = 3;
    int x = 0, y = 0, shelf = 0;
    const auto place = [&](int w, int h) {
        // (3 pixels apart: the smooth enlarged atlas's smaller copies (mipmaps) keep neighbours apart)
        if (x + w + kGap > kW) x = 0, y += shelf + kGap, shelf = 0;
        const Piece at{x, y, w, h};
        x += w + kGap, shelf = std::max(shelf, h);
        return at;
    };
    pieces_.assign(kPieces, Piece{});
    for (int i = 0; i < kPics; i++)
        if (!pics[size_t(i)].empty()) pieces_[size_t(i)] = place(pics[size_t(i)].w, pics[size_t(i)].h);
    const auto icon = [](int i) { return i < kPicTabCollection; };
    for (int i = 0; i < kPics; i++)
        if (icon(i) && !pics[size_t(i)].empty()) pieces_[size_t(kSil0 + i)] = place(pics[size_t(i)].w, pics[size_t(i)].h);
    glyphs_.assign(size_t(kSchemes) * 96, Glyph{});
    for (int s = 0; s < kSchemes; s++)
        for (int c = 32; c < 128; c++) {
            const ra::RomFont::Glyph* g = font.find(uint16_t(c));
            if (!g) continue;
            Glyph& out = glyphs_[size_t(s * 96 + c - 32)];
            out.at = place(font.cell_w, font.cell_h);
            out.left = g->left, out.advance = g->advance;
        }
    for (int i = 0; i < kPieces; i++) pieces_[size_t(i)].id = i;
    w_ = kW, h_ = y + shelf + kGap;
    px_.assign(size_t(w_) * size_t(h_), 0);
    const auto blit = [&](const ntr::RomPicture& p, const Piece& at, bool sil) {
        for (int r = 0; r < p.h; r++)
            for (int c = 0; c < p.w; c++) {
                const uint32_t v = p.argb[size_t(r) * size_t(p.w) + size_t(c)];
                px_[size_t(at.y + r) * size_t(w_) + size_t(at.x + c)] = sil ? silhouette_of(v) : v;
            }
    };
    for (int i = 0; i < kPics; i++) {
        if (!pieces_[size_t(i)].empty()) blit(pics[size_t(i)], pieces_[size_t(i)], false);
        if (!pieces_[size_t(kSil0 + i)].empty()) blit(pics[size_t(i)], pieces_[size_t(kSil0 + i)], true);
    }
    for (int s = 0; s < kSchemes; s++)
        for (int c = 32; c < 128; c++) {
            const ra::RomFont::Glyph* g = font.find(uint16_t(c));
            const Glyph& at = glyphs_[size_t(s * 96 + c - 32)];
            if (!g || at.at.empty()) continue;
            for (int r = 0; r < font.cell_h; r++)
                for (int k = 0; k < font.cell_w; k++) {
                    const int v = g->px[size_t(r * font.cell_w + k)];
                    if (v) px_[size_t(at.at.y + r) * size_t(w_) + size_t(at.at.x + k)] = kSchemeColors[s][std::min(v, 3) - 1];
                }
        }
    for (ntr::RomPicture& p : pics)
        if (p.parts.empty()) p = {};
    cells_ = std::move(pics), drawn_made_ = false;
    ok_ = true;
    enlarge(3);  // (3x: the phone's and a 1080p window's own size; mipmaps for smaller, smooth for larger)
    std::fprintf(stderr, "adventure menu: %d of %d pictures from the ROM, atlas %dx%d (xBR %dx)\n", kPics - missing_,
                 kPics, w_, h_, hd_k_);
}

void Art::enlarge(int k) {
    const int mode = k == 2 ? TF_XBR2 : k == 3 ? TF_XBR3 : TF_XBR4;
    k = texfilter_scale(mode);
    hd_px_.assign(size_t(w_) * size_t(k) * size_t(h_) * size_t(k), 0);
    const size_t hw = size_t(w_) * size_t(k);
    constexpr int kPad = 2;
    std::vector<uint8_t> in;
    const auto one = [&](const Piece& p, bool wrap) {
        if (p.empty()) return;
        // The piece with a border: its edge pixels repeated, or a tile's other side (cloth, wood: no seams)
        const int pw = p.w + 2 * kPad, ph = p.h + 2 * kPad;
        in.assign(size_t(pw) * size_t(ph) * 4, 0);
        for (int r = 0; r < ph; r++)
            for (int c = 0; c < pw; c++) {
                int sr = r - kPad, sc = c - kPad;
                if (wrap) sr = (sr + p.h) % p.h, sc = (sc + p.w) % p.w;
                else sr = std::clamp(sr, 0, p.h - 1), sc = std::clamp(sc, 0, p.w - 1);
                const uint32_t v = px_[size_t(p.y + sr) * size_t(w_) + size_t(p.x + sc)];
                uint8_t* q = &in[(size_t(r) * size_t(pw) + size_t(c)) * 4];
                q[0] = uint8_t((v >> 18) & 63), q[1] = uint8_t((v >> 10) & 63), q[2] = uint8_t((v >> 2) & 63);
                q[3] = uint8_t(v >> 27);
            }
        uint8_t* out = nullptr;
        int ow = 0, oh = 0;
        const bool done = texfilter_run(mode, in.data(), pw, ph, 1, &out, &ow, &oh) && ow == pw * k && oh == ph * k;
        for (int r = 0; r < p.h * k; r++)
            for (int c = 0; c < p.w * k; c++) {
                uint32_t v;
                if (done) {
                    const uint8_t* q = &out[(size_t(r + kPad * k) * size_t(ow) + size_t(c + kPad * k)) * 4];
                    const auto up = [](uint32_t x) { return (x << 2) | (x >> 4); };
                    const uint32_t a = (uint32_t(q[3]) << 3) | (uint32_t(q[3]) >> 2);
                    v = (a << 24) | (up(q[0]) << 16) | (up(q[1]) << 8) | up(q[2]);
                } else {
                    v = px_[size_t(p.y + r / k) * size_t(w_) + size_t(p.x + c / k)];  // (as it is, larger)
                }
                hd_px_[size_t(p.y * k + r) * hw + size_t(p.x * k + c)] = v;
            }
    };
    for (int i = 0; i < int(pieces_.size()); i++) one(pieces_[size_t(i)], i == kPicCloth || i == kPicWood);
    for (const Glyph& g : glyphs_) one(g.at, false);
    hd_k_ = k;
}

const ntr::DrawnAtlas& Art::drawn(const ntr::HdArtSheet& sheet) const {
    if (!drawn_made_)
        drawn_.build(cells_, sheet, [&](int i) { return pieces_[size_t(kSil0 + i)].empty() ? -1 : kSil0 + i; }, silhouette_of(0xFFFFFFFFu));
    drawn_made_ = true;
    return drawn_;
}

const Art::Piece& Art::piece(int id) const {
    static const Piece kNone;
    return id >= 0 && id < int(pieces_.size()) ? pieces_[size_t(id)] : kNone;
}

const Art::Glyph* Art::glyph(int scheme, unsigned char c) const {
    if (c < 32 || c >= 128 || scheme < 0 || scheme >= kSchemes) return nullptr;
    const Glyph& g = glyphs_[size_t(scheme * 96 + c - 32)];
    return g.at.empty() ? nullptr : &g;
}

int Art::text_width(const std::string& s) const {
    int w = 0;
    for (const char c : s)
        if (const Glyph* g = glyph(0, uint8_t(c))) w += g->advance + 1;
    return w > 0 ? w - 1 : 0;
}

}  // namespace st::showcase
