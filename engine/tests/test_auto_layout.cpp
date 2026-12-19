// Layout::Auto: AutoSettle, TwoPictures (one_picture), and auto_views layout math.
#include <cstdio>

#include "auto_settle.hpp"
#include "cameras.hpp"
#include "layout.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

static void test_auto_settle() {
    using ntr::AutoSettle;
    using ntr::AutoView;
    using Seen = AutoSettle::Seen;
    auto is = [](const AutoView& v, AutoView::Mode m, int main = -1) {
        return v.mode == m && (main < 0 || v.main == main);
    };

    const Seen play{false, false, true, false, 0, false};
    const Seen map{false, false, true, false, AutoSettle::kNoHud, false};
    const Seen title{true, false, true, false, AutoSettle::kNoHud, false};
    const Seen boss{true, false, true, false, 0, false};
    const Seen split{true, false, true, false, 0, true};
    const Seen talk{false, true, false, false, 0, false};
    const Seen black{false, true, true, false, 0, false};

    CHECK(is(AutoSettle::candidate(play), AutoView::BigSmall));
    CHECK(is(AutoSettle::candidate(map), AutoView::Stacked));
    CHECK(is(AutoSettle::candidate(title), AutoView::Stacked));
    CHECK(is(AutoSettle::candidate(boss), AutoView::Stacked));
    CHECK(is(AutoSettle::candidate(split), AutoView::Split));
    CHECK(is(AutoSettle::candidate(talk), AutoView::Single, 1));
    CHECK(is(AutoSettle::candidate(black), AutoView::Single, 0));
    CHECK(is(AutoSettle::candidate({false, false, false, false, 600, false}), AutoView::BigSmall));

    AutoSettle a;
    int switched = 0;
    for (int i = 0; i < 60; i++) {
        if (a.frame(map)) {
            switched = i + 1;
            break;
        }
    }
    CHECK(switched > 8 && switched <= AutoSettle::kSettle + 1);
    CHECK(is(a.now(), AutoView::Stacked));

    // Brief flashes don't trigger a switch during hold.
    CHECK(!a.frame(play));
    CHECK(is(a.now(), AutoView::Stacked));

    // loaded() resets hold and settles quickly.
    a.loaded();
    int fast = 0;
    for (int i = 0; i < 10; i++) {
        if (a.frame(talk)) {
            fast = i + 1;
            break;
        }
    }
    CHECK(fast > 0 && fast <= 5 && is(a.now(), AutoView::Single, 1));
}

static void test_cameras() {
    ntr::Camera a{}, b{};
    a.m[0] = b.m[0] = 4096;
    a.m[4] = b.m[4] = 4096;
    a.m[8] = b.m[8] = 4096;
    CHECK(ntr::one_picture(a, b));

    b.m[9] = 4096 * 5;  // far apart -> two pictures
    CHECK(!ntr::one_picture(a, b));

    ntr::TwoPictures tp;
    bool engine_top = false;
    for (int i = 0; i < ntr::TwoPictures::kAgree - 1; i++) {
        engine_top = !engine_top;
        CHECK(!tp.frame(true, engine_top, [] { return true; }));
    }
    engine_top = !engine_top;
    CHECK(tp.frame(true, engine_top, [] { return true; }));
    CHECK(!tp.frame(false, engine_top, [] { return true; }));
}

static void test_auto_views() {
    using ntr::AutoView;
    const ntr::Views big_bottom = ntr::auto_views(1920, 1080, {AutoView::BigSmall, 1});
    CHECK(big_bottom.top_shown && big_bottom.bottom_shown);
    CHECK(big_bottom.small_layer == 0);
    CHECK(big_bottom.bottom.w > big_bottom.top.w);
    CHECK(big_bottom.top.x >= big_bottom.bottom.x + big_bottom.bottom.w);

    const ntr::Views big_top = ntr::auto_views(1920, 1080, {AutoView::BigSmall, 0});
    CHECK(big_top.small_layer == 1);
    CHECK(big_top.top.w > big_top.bottom.w);

    const ntr::Views split = ntr::auto_views(1920, 1080, {AutoView::Split, 1});
    CHECK(split.top_shown && split.bottom_shown && split.small_layer == -1);
    CHECK(split.bottom.y > split.top.y + split.top.h);

    const ntr::Views single = ntr::auto_views(1920, 1080, {AutoView::Single, 0});
    CHECK(single.top_shown && !single.bottom_shown && single.small_layer == -1);
}

int main() {
    test_auto_settle();
    test_cameras();
    test_auto_views();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("all tests passed");
    return 0;
}
