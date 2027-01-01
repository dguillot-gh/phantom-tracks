// The dialogue choice selector (frontend/src/choice_select.hpp): finding the answers among the text boxes, Up / Down,
// A's tap, B's, and the keys kept from the game; the ring round the chosen one
// (frontend/src/focus_ring.hpp).
#include <cstdint>
#include <cstdio>
#include <vector>

#include "choice_select.hpp"
#include "focus_ring.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using ntr::ChoiceBox;
using ntr::ChoiceSelect;

namespace {
// Spirit Tracks's "Do you want to hear how to drive the train again?": two answer bubbles on the right, the
// question's two lines below them.
const ChoiceBox kQuestion{8, 136, 248, 176};
const ChoiceBox kGood{152, 72, 248, 88};
const ChoiceBox kYeah{152, 104, 248, 120};

std::vector<ChoiceBox> answers() { return {kGood, kYeah}; }

void find() {
    // The two answers, top first, whatever order the game drew them in.
    std::vector<ChoiceBox> got = ntr::find_choices({kQuestion, kYeah, kGood});
    CHECK(got.size() == 2);
    if (got.size() == 2) CHECK(got[0].y0 == kGood.y0 && got[1].y0 == kYeah.y0);
    // Right edges lined up, widths differing (Phantom Hourglass's "Yes" / "No" sized to their words).
    got = ntr::find_choices({{200, 60, 248, 76}, {184, 84, 248, 100}});
    CHECK(got.size() == 2);
    // Side by side.
    got = ntr::find_choices({{40, 150, 100, 166}, {140, 150, 200, 166}});
    CHECK(got.size() == 2);
    if (got.size() == 2) CHECK(got[0].x0 == 40);
    // The question alone, or one line of it: no answers.
    CHECK(ntr::find_choices({kQuestion}).empty());
    CHECK(ntr::find_choices({kQuestion, kGood}).empty());
    // Not lined up, or of other heights: not a set.
    CHECK(ntr::find_choices({{20, 40, 80, 56}, {150, 80, 230, 96}}).empty());
    CHECK(ntr::find_choices({{150, 40, 230, 56}, {150, 64, 230, 88}}).empty());
    // A long list (a menu): no.
    CHECK(ntr::find_choices({{20, 20, 100, 36}, {20, 40, 100, 56}, {20, 60, 100, 76}, {20, 80, 100, 96},
                             {20, 100, 100, 116}}).empty());
    // Two sets: unclear, no.
    CHECK(ntr::find_choices({kGood, kYeah, {8, 20, 60, 36}, {8, 44, 60, 60}}).empty());
    // A box drawn twice in a frame is one.
    CHECK(ntr::find_choices({kGood, kGood, kYeah}).size() == 2);
    // The question needed: here (on this screen or the other one), or not.
    CHECK(ntr::find_choices({kGood, kYeah}, 0, true).empty());
    CHECK(ntr::find_choices({kGood, kYeah}, 1, true).size() == 2);
    CHECK(ntr::find_choices({kQuestion, kGood, kYeah}, 0, true).size() == 2);
}

// Steps `frames` frames with the answers up and nothing pressed.
void idle(ChoiceSelect& c, int frames) {
    for (int i = 0; i < frames; i++) c.step(answers(), 0, 0);
}

void select_and_tap() {
    ChoiceSelect c;
    ChoiceSelect::Out o = c.step(answers(), 0, 0);
    CHECK(o.active && !o.touch && c.index() == 0);
    // A right as the answers come (mashing through the text): nothing chosen, and the game does not see it.
    o = c.step(answers(), ntr::KeyA, ntr::KeyA);
    CHECK(!o.touch && (o.keys & ntr::KeyA));
    idle(c, ChoiceSelect::kArmFrames);
    // Down: the second; Down again: still the second (no wrapping); Up: the first; Down.
    o = c.step(answers(), ntr::KeyDown, ntr::KeyDown);
    CHECK(c.index() == 1 && (o.keys & ntr::KeyDown));
    c.step(answers(), 0, 0);
    c.step(answers(), ntr::KeyDown, ntr::KeyDown);
    CHECK(c.index() == 1);
    c.step(answers(), ntr::KeyUp, ntr::KeyUp);
    CHECK(c.index() == 0);
    c.step(answers(), ntr::KeyDown, ntr::KeyDown);
    ChoiceBox h;
    CHECK(c.highlighted(h) && h.y0 == kYeah.y0);
    // A: a tap on "Yeah." for kTapFrames frames, then the stylus up; A held meanwhile is not the game's.
    o = c.step(answers(), ntr::KeyA, ntr::KeyA);
    CHECK(o.touch && o.x == 200 && o.y == 112 && (o.keys & ntr::KeyA));
    for (int i = 1; i < ChoiceSelect::kTapFrames; i++) {
        o = c.step({}, ntr::KeyA, 0);  // (the answers gone already: the tap goes on)
        CHECK(o.touch && o.x == 200 && o.y == 112);
    }
    o = c.step({}, ntr::KeyA, 0);
    CHECK(!o.touch && (o.keys & ntr::KeyA));
    // Still held after the selector went: still not the game's, until let go.
    o = c.step({}, ntr::KeyA, 0);
    CHECK(!o.active && (o.keys & ntr::KeyA));
    o = c.step({}, 0, 0);
    o = c.step({}, ntr::KeyA, ntr::KeyA);
    CHECK(o.keys == 0);  // (a new press, no selector: the game's)
}

void stick() {
    ChoiceSelect c;
    idle(c, 1);
    // Pushed down: one step, however long it stays; back, then down again: another.
    c.step(answers(), 0, 0, 0.0f, 0.9f);
    c.step(answers(), 0, 0, 0.0f, 0.9f);
    CHECK(c.index() == 1);
    c.step(answers(), 0, 0, 0.0f, 0.0f);
    c.step(answers(), 0, 0, 0.0f, -0.9f);
    CHECK(c.index() == 0);
    // Side by side: the stick's X.
    ChoiceSelect r;
    const std::vector<ChoiceBox> row{{40, 150, 100, 166}, {140, 150, 200, 166}};
    r.step(row, 0, 0);
    r.step(row, 0, 0, 0.0f, 0.9f);
    CHECK(r.index() == 0);
    r.step(row, 0, 0, 0.9f, 0.0f);
    CHECK(r.index() == 1);
}

void lost() {
    ChoiceSelect c;
    idle(c, 2);
    c.step(answers(), ntr::KeyDown, ntr::KeyDown);
    // A few frames without the answers (a frame's text not drawn): still up, still the second.
    for (int i = 0; i < ChoiceSelect::kLostFrames; i++) CHECK(c.step({}, 0, 0).active);
    CHECK(c.step(answers(), 0, 0).active && c.index() == 1);
    // Gone for good: down, and the keys are the game's again.
    for (int i = 0; i <= ChoiceSelect::kLostFrames; i++) c.step({}, 0, 0);
    const ChoiceSelect::Out o = c.step({}, ntr::KeyDown, ntr::KeyDown);
    CHECK(!o.active && o.keys == 0);
    // A key held when the answers come is kept from the game until let go, and is no press for them.
    ChoiceSelect d;
    ChoiceSelect::Out p = d.step(answers(), ntr::KeyDown, 0);
    CHECK(d.index() == 0 && (p.keys & ntr::KeyDown));
    // Not the selector's keys: the game's.
    p = d.step(answers(), ntr::KeyL | ntr::KeyX, ntr::KeyX);
    CHECK((p.keys & (ntr::KeyL | ntr::KeyX)) == 0);
}
// Phantom Hourglass's Yes / No (as logged in game: "Eh? You want to leave this island?"): the question's box and one
// box beside it with an answer on each line.
void lines() {
    const std::vector<ChoiceBox> boxes{{16, 127, 240, 167}, {166, 29, 246, 125}};
    const std::vector<ChoiceBox> lines{{24, 131, 200, 147}, {24, 149, 120, 165},  // the question's two lines
                                       {196, 44, 216, 60}, {198, 92, 214, 108}};  // "Yes", "No"
    // No separate boxes for them...
    CHECK(ntr::find_choices(boxes, 0, true).empty());
    // ... the lines of the narrow box: each across the box's width.
    std::vector<ChoiceBox> got = ntr::find_answers(boxes, lines, 0, true);
    CHECK(got.size() == 2);
    if (got.size() == 2) {
        CHECK(got[0].x0 == 166 && got[0].x1 == 246 && got[0].y0 < 60 && got[0].y1 > 44);
        CHECK(got[1].y0 < 108 && got[1].y1 > 92);
        CHECK(got[0].cx() == 206);
    }
    // The question's box alone (its lines too): no answers (too wide to be a bubble).
    CHECK(ntr::find_answers({boxes[0]}, {lines[0], lines[1]}, 0, true).empty());
    // The answers' box alone, nothing else shown: not taken (no question), unless the question is on the other screen.
    CHECK(ntr::find_answers({boxes[1]}, {lines[2], lines[3]}, 0, true).empty());
    CHECK(ntr::find_answers({boxes[1]}, {lines[2], lines[3]}, 1, true).size() == 2);
    // One line in it (a sign's single line): no.
    CHECK(ntr::find_answers(boxes, {lines[0], lines[1], lines[2]}, 0, true).empty());
    // Lines of other heights: no.
    CHECK(ntr::find_answers(boxes, {lines[2], {198, 92, 214, 124}}, 0, true).empty());
    // Separate boxes come first (Spirit Tracks's bubbles).
    CHECK(ntr::find_answers({kQuestion, kGood, kYeah}, {}, 0, true).size() == 2);
}

// A question outside a conversation (Spirit Tracks's "Save your progress?"): the answers over a message's wide box
// are its answers; a menu's labels, with no such box or one that is not under them, are not.
void outside_conversation() {
    const ChoiceBox message{16, 147, 240, 187}, yes{145, 98, 199, 119}, no{145, 125, 199, 146};
    const std::vector<ChoiceBox> both = ntr::find_answers({message, yes, no}, {}, 0, true);
    CHECK(both.size() == 2);
    CHECK(ntr::answers_a_message({message, yes, no}, both));
    CHECK(!ntr::answers_a_message({message, yes, no}, {}));          // (a message alone: "Saving...")
    CHECK(!ntr::answers_a_message({yes, no}, both));                 // labels alone
    CHECK(!ntr::answers_a_message({{100, 147, 200, 187}, yes, no}, both));  // over a narrow box
    CHECK(!ntr::answers_a_message({{16, 4, 240, 24}, yes, no}, both));      // under a title
    CHECK(!ntr::answers_a_message({{16, 110, 240, 130}, yes, no}, both));   // beside one, not all above it
}

// A cutscene's message, no answers: A taps it (the game not seeing that A), the D-pad stays the game's.
void message() {
    ChoiceSelect c;
    const ChoiceBox m = ntr::message_box({kGood, kQuestion});
    CHECK(m.y0 == kQuestion.y0);  // (the biggest)
    const ChoiceBox mid = ntr::message_box({});
    CHECK(mid.cx() == 128.0f && mid.cy() == 96.0f);  // (on the other screen: the touch screen's middle)
    ChoiceSelect::Out o = c.step({}, ntr::KeyDown, ntr::KeyDown, 0, 0, &m);
    CHECK(!o.touch && o.keys == 0);
    o = c.step({}, ntr::KeyA, ntr::KeyA, 0, 0, &m);
    CHECK(o.touch && o.x == 128 && o.y == 156 && (o.keys & ntr::KeyA));
    for (int i = 1; i < ChoiceSelect::kTapFrames; i++) CHECK(c.step({}, ntr::KeyA, 0, 0, 0, &m).touch);
    o = c.step({}, ntr::KeyA, 0, 0, 0, &m);
    CHECK(!o.touch && (o.keys & ntr::KeyA));  // (still held: not the game's)
    c.step({}, 0, 0, 0, 0, &m);
    // Each press a page: the next A taps again.
    CHECK(c.step({}, ntr::KeyA, ntr::KeyA, 0, 0, &m).touch);
    // Answers come: they come first (A not yet, as ever).
    ChoiceSelect d;
    o = d.step(answers(), ntr::KeyA, ntr::KeyA, 0, 0, &m);
    CHECK(!o.touch && o.active);
    // No message: A is the game's.
    ChoiceSelect e;
    CHECK(e.step({}, ntr::KeyA, ntr::KeyA).keys == 0);
}

// A treasure held up, in no conversation: A and B both turn its page, with no pointer.
void item_message() {
    ntr::HeldMessage h;
    h.message = true;
    CHECK(ntr::held_message(h));
    h.link_free = true;  // (a sign's or a label's box while Link walks: not one)
    CHECK(!ntr::held_message(h));
    h.link_free = false, h.conversation = true;
    CHECK(!ntr::held_message(h));
    h.conversation = false, h.other_screen = true;  // (the Collection's letters, a map, the menu bar)
    CHECK(!ntr::held_message(h));
    CHECK(!ntr::held_message({}));
    CHECK(ntr::held_message_keys(ntr::KeyB | ntr::KeyUp) == (ntr::KeyA | ntr::KeyUp));
    CHECK(ntr::held_message_keys(ntr::KeyA) == ntr::KeyA && ntr::held_message_keys(0) == 0);
    const ChoiceBox m = ntr::message_box({kQuestion});
    for (const uint32_t key : {uint32_t(ntr::KeyA), uint32_t(ntr::KeyB)}) {
        ChoiceSelect c;
        const uint32_t k = ntr::held_message_keys(key);
        const ChoiceSelect::Out o = c.step({}, k, k, 0, 0, &m);  // (at once, nothing pushed first)
        CHECK(o.touch && o.x == 128 && o.y == 156);
        for (int i = 1; i < ChoiceSelect::kTapFrames; i++) CHECK(c.step({}, k, 0, 0, 0, &m).touch);
        CHECK(!c.step({}, k, 0, 0, 0, &m).touch);  // (held: one page)
        c.step({}, 0, 0, 0, 0, &m);
        CHECK(c.step({}, k, k, 0, 0, &m).touch);  // (the next page)
    }
}

// A conversation that stays open while the player taps around (a shop): the games pass no message while the pointer is
// up, so A is the pointer's there - and the page's again once the pointer is put away. Answers still take A.
void pointer_in_conversation() {
    const ChoiceBox m = ntr::message_box({kQuestion});
    ChoiceSelect c;
    c.step({}, 0, 0, 0, 0, &m);  // (the pointer away: the page's)
    ChoiceSelect::Out o = c.step({}, ntr::KeyA, ntr::KeyA, 0, 0, nullptr);  // (the pointer up)
    CHECK(!o.touch && !o.active && o.keys == 0);
    o = c.step({}, ntr::KeyA, 0, 0, 0, nullptr);
    CHECK(!o.touch && o.keys == 0);  // (held: still the pointer's)
    c.step({}, 0, 0, 0, 0, nullptr);
    o = c.step({}, ntr::KeyA, ntr::KeyA, 0, 0, &m);  // (the pointer put away: A turns the page again)
    CHECK(o.touch && (o.keys & ntr::KeyA));
    // A held from the page into the pointer: the selector's until let go, so the pointer does not also tap.
    ChoiceSelect d;
    d.step({}, ntr::KeyA, ntr::KeyA, 0, 0, &m);
    o = d.step({}, ntr::KeyA, 0, 0, 0, nullptr);
    CHECK(o.keys & ntr::KeyA);
    for (int i = 0; i < ChoiceSelect::kTapFrames + 1; i++) d.step({}, 0, 0, 0, 0, nullptr);
    CHECK(d.step({}, ntr::KeyA, ntr::KeyA, 0, 0, nullptr).keys == 0);
    // Answers on screen: the selector's, pointer or not.
    ChoiceSelect e;
    o = e.step(answers(), ntr::KeyA, ntr::KeyA, 0, 0, nullptr);
    CHECK(o.active && (o.keys & ntr::KeyA));
}
// A question that may erase a file: it starts on the last answer ("No"), and Up still reaches the first.
void starts_on_the_last() {
    ChoiceSelect c;
    const int last = int(answers().size()) - 1;
    c.step(answers(), 0, 0, 0, 0, nullptr, true);
    CHECK(last > 0 && c.index() == last);
    c.step(answers(), 0, 0, 0, 0, nullptr, true);  // (still up: it stays where the player has it)
    c.step(answers(), ntr::KeyUp, ntr::KeyUp, 0, 0, nullptr, true);
    CHECK(c.index() == last - 1);
    c.step(answers(), 0, 0, 0, 0, nullptr, true);
    CHECK(c.index() == last - 1);
}
// B chooses the last answer ("No"), wherever the highlight is; not while the pointer is up (its B puts it away).
void b_is_the_last() {
    ChoiceSelect c;
    idle(c, ChoiceSelect::kArmFrames);
    ChoiceSelect::Out o = c.step(answers(), ntr::KeyB, ntr::KeyB);
    CHECK(o.touch && o.x == 200 && o.y == 112 && (o.keys & ntr::KeyB) && c.index() == 1);
    for (int i = 0; i < 12; i++) CHECK(c.step({}, ntr::KeyB, 0).keys & ntr::KeyB);  // (held: no roll after it)
    c.step({}, 0, 0);
    CHECK(c.step({}, ntr::KeyB, ntr::KeyB).keys == 0);  // (a new press: the game's)
    ChoiceSelect p;
    for (int i = 0; i < 40; i++) p.step(answers(), 0, 0, 0, 0, nullptr, false, false);
    o = p.step(answers(), ntr::KeyB, ntr::KeyB, 0, 0, nullptr, false, false);
    CHECK(!o.touch && !(o.keys & ntr::KeyB) && p.index() == 0);
}

// The text before the answers skipped with A or B, held or pressed again and again: never an answer. Left alone for a
// moment, the next press is one.
void never_from_the_text() {
    for (const uint32_t key : {uint32_t(ntr::KeyA), uint32_t(ntr::KeyB)}) {
        for (const int every : {2, 4, 8, 12, 15}) {  // (frames from press to press)
            ChoiceSelect c;
            const ChoiceBox page = ntr::message_box({kQuestion});
            for (int i = 0; i < 60; i++) c.step({}, i % every ? 0u : key, i % every ? 0u : key, 0, 0, &page);
            for (int i = 0; i < 8; i++) c.step({}, 0, 0);  // (the page's own tap over)
            for (int i = 0; i < 300; i++) {
                const ChoiceSelect::Out o = c.step(answers(), i % every ? 0u : key, i % every ? 0u : key);
                CHECK(!o.touch);
                CHECK(i % every || (o.keys & key));  // (nor does the game see it)
            }
            idle(c, ntr::PressGuard::kQuietFrames);
            CHECK(c.step(answers(), key, key).touch);
        }
        ChoiceSelect h;  // (held all through)
        for (int i = 0; i < 100; i++) CHECK(!h.step(answers(), key, i == 0 ? key : 0u).touch);
        idle(h, ntr::PressGuard::kQuietFrames);
        CHECK(h.step(answers(), key, key).touch);
    }
}

// The bubbles still up a while after one is chosen: the highlight does not jump back to the first. The next question,
// as many answers, starts on its first again.
void stays_on_the_chosen() {
    ChoiceSelect c;
    idle(c, ChoiceSelect::kArmFrames);
    c.step(answers(), ntr::KeyDown, ntr::KeyDown);
    CHECK(c.step(answers(), ntr::KeyA, ntr::KeyA).touch);
    int down = 1;
    for (int i = 0; i < 15; i++) down += c.step(answers(), 0, 0).touch;
    CHECK(down == ChoiceSelect::kTapFrames && c.index() == 1);
    // (not taken by the game: a press counts again)
    idle(c, ChoiceSelect::kArmFrames);
    CHECK(c.step(answers(), ntr::KeyA, ntr::KeyA).touch);
    for (int i = 0; i < 6; i++) c.step(answers(), 0, 0);
    ChoiceBox h;
    for (int i = 0; i <= ChoiceSelect::kPickedLost; i++) c.step({}, 0, 0);
    CHECK(!c.highlighted(h));  // (gone with its bubble)
    c.step(answers(), 0, 0);
    CHECK(c.index() == 0);
}

// The ring: round the answer as shown, in any window; its lines a share of the picture's height; dark with the game's
// fade, and nothing at all once that is black.
void ring() {
    struct Shape {
        float w, h;
        int extra;
    };
    for (const Shape& s : {Shape{1024, 768, 0}, Shape{1280, 800, 26}, Shape{1920, 1080, 43}, Shape{2560, 1080, 100}, Shape{700, 900, 0}}) {
        const float sh = std::min(s.h, s.w * 192.0f / (256.0f + 2.0f * float(s.extra)));
        const ntr::Rect screen{0, s.h - sh, s.w, sh};
        const ntr::Rect at = ntr::choice_place(kYeah, screen, s.extra);
        const float px = s.w / (256.0f + 2.0f * float(s.extra));
        CHECK(std::fabs(at.x - (152.0f + float(s.extra)) * px) < 0.1f && std::fabs(at.w - 96.0f * px) < 0.1f);
        CHECK(std::fabs(at.y - (screen.y + 104.0f * sh / 192.0f)) < 0.1f && std::fabs(at.h - 16.0f * sh / 192.0f) < 0.1f);
        for (const double t : {0.0, 0.5, 1.5}) {
            int n = 0, gold = 0;
            const float reach = sh * 0.06f;
            ntr::focus_ring(at, sh, t, 1.0f, [&](const ntr::Rect& r, float radius, uint32_t argb, float border) {
                n++, gold += argb == 0xFFFFDF78u;
                CHECK(r.w > 0 && r.h > 0 && radius >= 0 && border >= 0);
                CHECK(r.x > at.x - reach && r.y > at.y - reach && r.x + r.w < at.x + at.w + reach && r.y + r.h < at.y + at.h + reach);
            });
            CHECK(n == 26 && gold == 1);
        }
        uint32_t most = 0;
        ntr::focus_ring(at, sh, 0, 0.5f, [&](const ntr::Rect&, float, uint32_t argb, float) { most = std::max(most, argb >> 24); });
        CHECK(most == 128);
        ntr::focus_ring(at, sh, 0, 0.0f, [&](const ntr::Rect&, float, uint32_t, float) { CHECK(false); });
    }
    // The whole bubble: round the text on every side, clear of the next answer's words, on the screen.
    for (const std::vector<ChoiceBox>& two : {answers(), ntr::find_answers({{16, 127, 240, 167}, {166, 29, 246, 125}},
                                                                          {{190, 81, 221, 97}, {170, 107, 241, 123}}, 0, true)}) {
        CHECK(two.size() == 2);
        if (two.size() != 2) continue;
        const ChoiceBox a = ntr::answer_bubble(two[0]), z = ntr::answer_bubble(two[1]);
        CHECK(a.x0 < two[0].x0 && a.x1 > two[0].x1 && a.y0 < two[0].y0 && a.y1 > two[0].y1);
        CHECK(a.y1 < two[1].cy() - 8 + 0.1f && z.y0 > two[0].cy() + 8 - 0.1f && z.x1 < 256);
    }
    // A piece the widescreen moved takes its answer along.
    ntr::HudMove m;
    m.x0 = 128, m.y0 = 0, m.x1 = 256, m.y1 = 192, m.dx = 40;
    CHECK(ntr::choice_place(kYeah, {0, 0, 336, 192}, 40, &m, 1).x == 152 + 40 + 40);
}
}  // namespace

// A direction held while A turns the last page is the game's again once the tap is over; the A still held is not.
static void test_direction_held_through_talk() {
    ntr::ChoiceSelect c;
    const ntr::ChoiceBox page{40, 140, 216, 172};
    const uint32_t both = ntr::KeyLeft | ntr::KeyA;
    CHECK(c.step({}, ntr::KeyLeft, ntr::KeyLeft, 0, 0, &page).keys == 0);
    CHECK(c.step({}, both, ntr::KeyA, 0, 0, &page).touch);
    for (int i = 0; i < ntr::ChoiceSelect::kTapFrames; i++) c.step({}, both, 0, 0, 0, nullptr);
    const auto o = c.step({}, both, 0, 0, 0, nullptr);
    CHECK((o.keys & ntr::KeyLeft) == 0);
    CHECK(o.keys & ntr::KeyA);
    CHECK(c.step({}, ntr::KeyLeft, 0, 0, 0, nullptr).keys == 0);
}

int main() {
    test_direction_held_through_talk();
    starts_on_the_last();
    b_is_the_last();
    never_from_the_text();
    stays_on_the_chosen();
    ring();
    message();
    item_message();
    pointer_in_conversation();
    lines();
    outside_conversation();
    find();
    select_and_tap();
    stick();
    lost();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("choice_select: all passed\n");
    return 0;
}
