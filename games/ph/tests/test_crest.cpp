// The crest door's automatic lid (frontend/src/ph_crest.hpp): fired once when a sea chart is opened in that room,
// never for the Sea Chart's overview, the floor map, another room or another course. The RAM values are those read there in play.
#include <cstdint>
#include <cstdio>
#include <map>

#include "ph_crest.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace {

using ph::crest::Seen;

// The screens at the crest door (course 37, map 8), as read there in play.
Seen playing() { return {37, 8, 0x20006u, 1}; }
Seen tablet() { return {37, 8, 0x20006u, 55}; }   // the crest's picture on the touch screen
Seen opening() { return {37, 8, 0x20009u, 2}; }   // a map coming down (the floor map, or the Sea Chart)
Seen settling() { return {37, 8, 0x20009u, 3}; }  // either of the two maps, about to open
Seen floor_map() { return {37, 8, 0x20009u, 4}; }
Seen overview() { return {37, 8, 0x20009u, 44}; }  // the Sea Chart's four quadrants: closing here stamps nothing
Seen zooming() { return {37, 8, 0x20009u, 45}; }
Seen sea_chart() { return {37, 8, 0x20009u, 4}; }  // the chart opened from it (the floor map's own mode)
Seen zoom_out() { return {37, 8, 0x20009u, 46}; }

// How many times the lid closes over `frames` frames of `s`.
int fires(ph::crest::AutoLid& lid, const Seen& s, int frames) {
    int n = 0;
    for (int i = 0; i < frames; i++) n += lid.step(s);
    return n;
}

void test_both_ways_to_the_chart() {
    for (const Seen& from : {tablet(), playing()}) {  // (the tablet's own Sea Chart button; the menu bar's)
        ph::crest::AutoLid lid;
        CHECK(fires(lid, from, 200) == 0);
        CHECK(fires(lid, opening(), 40) == 0);
        CHECK(fires(lid, overview(), 300) == 0);  // the overview: not yet
        CHECK(fires(lid, zooming(), 37) == 0);
        CHECK(fires(lid, settling(), 10) == 0);
        CHECK(fires(lid, sea_chart(), ph::crest::kSettleFrames - 1) == 0);
        CHECK(lid.step(sea_chart()));                  // fully in view: the lid
        CHECK(fires(lid, sea_chart(), 1000) == 0);     // (asleep and after: still up, not again)
        CHECK(fires(lid, zoom_out(), 40) == 0);
        CHECK(fires(lid, overview(), 100) == 0);
        CHECK(fires(lid, zooming(), 40) == 0);
        CHECK(fires(lid, sea_chart(), 100) == 1);      // another chart: again
    }
}

void test_only_the_sea_chart_at_the_door() {
    ph::crest::AutoLid lid;
    CHECK(fires(lid, opening(), 40) == 0);
    CHECK(fires(lid, settling(), 10) == 0);
    CHECK(fires(lid, floor_map(), 500) == 0);  // the floor's own map: the same mode, but it never zoomed in
    CHECK(fires(lid, zooming(), 40) == 0);     // backed out before it settled: never
    CHECK(fires(lid, sea_chart(), 10) == 0);
    CHECK(fires(lid, overview(), 200) == 0);
    CHECK(fires(lid, zooming(), 40) == 0);     // gone back to play: forgotten
    CHECK(fires(lid, playing(), 1) == 0);
    CHECK(fires(lid, floor_map(), 500) == 0);
    for (int other = 0; other < 2; other++) {  // another floor, another course (the sea)
        Seen z = zooming(), c = sea_chart();
        if (other) z.course = c.course = 0;
        else z.map = c.map = 6;
        CHECK(fires(lid, z, 40) == 0);
        CHECK(fires(lid, c, 500) == 0);
    }
}

void test_reads_only_at_the_door() {
    std::map<uint32_t, uint32_t> ram = {{0x027E0708u, 0x20009u}, {0x027E077Cu, 45}};
    int reads = 0;
    auto peek = [&](uint32_t a) {
        reads++;
        return ram[a];
    };
    Seen s = ph::crest::read(peek, 37, 8, ph::game_memory::kUsa);
    CHECK(ph::crest::map_at_crest(s) && s.touch_mode == ph::crest::kZooming);
    reads = 0;
    s = ph::crest::read(peek, 37, 8, ph::game_memory::for_release(ph::Release::Unknown));
    CHECK(reads == 0 && !ph::crest::map_at_crest(s));
    ram = {{0x027E0704u, 0x20009u}, {0x027E0778u, 45}};  // (the Korean release: 4 lower)
    s = ph::crest::read(peek, 37, 8, ph::game_memory::kKorea);
    CHECK(ph::crest::map_at_crest(s) && s.touch_mode == ph::crest::kZooming);
    reads = 0;
    s = ph::crest::read(peek, 11, 0, ph::game_memory::kEurope);  // elsewhere: nothing is read
    CHECK(reads == 0 && !ph::crest::map_at_crest(s));
}

}  // namespace

int main() {
    test_only_the_sea_chart_at_the_door();
    test_both_ways_to_the_chart();
    test_reads_only_at_the_door();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("crest: all tests passed\n");
    return 0;
}
