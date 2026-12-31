// ph_sand_timer.hpp: the temple's time from the map screen's sprites (as read in the game: 11:55 on 1F, USA).
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "ph_sand_timer.hpp"
#include "ph_timer_art.hpp"

static int failures = 0;
#define CHECK(x) do { if (!(x)) std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x), failures++; } while (0)

namespace {
ntr::ObjRect obj(int x, int y, int w, int h, int a2) {
    ntr::ObjRect o;
    o.x0 = float(x), o.y0 = float(y), o.x1 = float(x + w), o.y1 = float(y + h);
    o.a2 = uint16_t(a2), o.palette = a2 >> 12;
    return o;
}
// The sprites of a time, their pictures at tile `base` (the first hourglass), as the game places them.
std::vector<ntr::ObjRect> objs(int minutes, int seconds, int glass, bool low, int base, bool tens = true) {
    const int pal = low ? 0x9000 : 0x8000, zero = pal | (base + 16);
    std::vector<ntr::ObjRect> v;
    if (tens) v.push_back(obj(27, 7, 16, 16, zero + minutes / 10));
    v.push_back(obj(40, 7, 16, 16, zero + minutes % 10));
    v.push_back(obj(61, 7, 16, 16, zero + seconds / 10));
    v.push_back(obj(74, 7, 16, 16, zero + seconds % 10));
    v.push_back(obj(89, 6, 8, 8, 32993));  // (a mark on the map)
    v.push_back(obj(54, 7, 8, 16, zero + 10));
    v.push_back(obj(-1, 1, 32, 32, 0x8000 | (base + 4 * glass)));
    v.push_back(obj(94, 30, 16, 16, 23703));
    return v;
}
}  // namespace

int main() {
    using ph::sand_timer::read;
    using ph::sand_timer::Timer;
    CHECK(!read({}).shown);
    CHECK((read(objs(11, 55, 2, false, 181)) == Timer{true, false, 2, 11, 55}));
    CHECK((read(objs(25, 0, 0, false, 181)) == Timer{true, false, 0, 25, 0}));
    CHECK((read(objs(0, 9, 3, true, 181)) == Timer{true, true, 3, 0, 9}));
    CHECK((read(objs(9, 59, 1, false, 300)) == Timer{true, false, 1, 9, 59}));         // (elsewhere in video memory)
    CHECK((read(objs(9, 59, 1, false, 300, false)) == Timer{true, false, 1, 9, 59}));  // (no leading zero)
    for (size_t gone = 1; gone < 7; gone++) {  // (a part missing: no timer; the mark, 4, does not matter)
        auto v = objs(11, 55, 0, false, 181);
        v.erase(v.begin() + long(gone));
        CHECK(read(v).shown == (gone == 4));
    }
    auto low = objs(11, 55, 0, false, 181);  // (on its way up to the corner, as the sand starts: the timer too)
    for (auto& o : low) o.y0 += 60, o.y1 += 60;
    CHECK((read(low) == Timer{true, false, 0, 11, 55}));
    {  // (taken off the minimap: hidden, its time still to be read; other sprites are left as they are)
        std::vector<size_t> parts;
        const auto v = objs(11, 55, 2, false, 181);
        CHECK(read(v, &parts).shown && parts.size() == 6 && std::find(parts.begin(), parts.end(), size_t(4)) == parts.end());
        using namespace ph::sand_timer;
        ntr::ObjRect r;
        CHECK(put_back(take_off(0x0007)) == 0x0007 && put_back(take_off(0x8007)) == 0x8007);
        CHECK(!ntr::obj_rect(take_off(0x0007), 0x401B, 0x80C6, r) && ntr::obj_rect(0x0007, 0x401B, 0x80C6, r));
        CHECK(put_back(0x0200) == 0x0200 && put_back(0x02C0) == 0x02C0 && put_back(0x1007) == 0x1007);
    }
    {  // (our own drawings of it: every part is on the sheet; taken from there with its colours, the red digits apart)
        std::vector<ntr::HdArtPiece> pieces;
        std::ifstream in(NTR_HD_ART_TXT);
        for (std::string line; std::getline(in, line);) {
            unsigned id, r, g, b;
            int w, h, x, y;
            if (std::sscanf(line.c_str(), "%x %d %d %d %d %u %u %u", &id, &w, &h, &x, &y, &r, &g, &b) == 8)
                pieces.push_back({id, int16_t(w), int16_t(h), 0, 0, {uint8_t(r), uint8_t(g), uint8_t(b)}});
        }
        using namespace ph::timer_art;
        std::vector<uint32_t> rgba(size_t(40 * int(pieces.size()) * 40));  // (each piece one colour of its own, half clear)
        for (size_t i = 0; i < pieces.size(); i++) {
            pieces[i].y = int(i) * 40;
            for (int k = 0; k < 40 * 40; k++) rgba[i * 1600 + size_t(k)] = 0x80000000u | uint32_t(i >> 6) << 8 | uint32_t(i & 63);
        }
        ntr::HdArtSheet sheet{40, int(pieces.size()) * 40, 1, rgba.data(), pieces.data(), int(pieces.size())};
        const Picture p = build(&sheet);
        CHECK(p.ok() && p.w == kW && p.h == kH);
        const auto at = [&](const Cell& c) { return p.ok() ? p.argb[size_t(c.y) * kW + size_t(c.x)] : 0u; };
        for (int d = 0; d < 11; d++) CHECK(at(digit(d, false)) != at(digit(d, true)) && at(digit(d, true)) >> 24 == 0x80);
        for (int i = 0; i < 4; i++) CHECK(at(glass(i)) >> 24 == 0x80);
        CHECK(p.ok() && p.argb[33] == 0x00F6F6F6u);
        CHECK(!build(nullptr).ok());
        sheet.count = 1;
        CHECK(!build(&sheet).ok());
    }
    std::printf(failures ? "sand timer: %d failed\n" : "sand timer: ok\n", failures);
    return failures != 0;
}
