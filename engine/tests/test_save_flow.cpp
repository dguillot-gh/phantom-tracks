// Unit tests for ntr::SaveFlow (engine/frontend/src/save_flow.hpp).
#include "save_flow.hpp"

#include <cstdio>
#include <string>

namespace {

int g_failures = 0;
#define CHECK(expr)                                                                      \
    do {                                                                                 \
        if (!(expr)) {                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);         \
            g_failures++;                                                                \
        }                                                                                \
    } while (0)

void test_confirm_and_cancel() {
    ntr::SaveFlow sf;
    CHECK(sf.state() == ntr::SaveFlow::State::Idle);
    CHECK(!sf.active());
    CHECK(!sf.dialog_open());
    CHECK(!sf.toast_visible());

    sf.request();
    CHECK(sf.state() == ntr::SaveFlow::State::Confirm);
    CHECK(sf.dialog_open());
    CHECK(sf.choice() == 0);

    // Move to Cancel and confirm with A.
    ntr::SaveFlow::In in;
    in.pressed = ntr::SaveFlowKeys::kRight;
    auto out = sf.step(in);
    CHECK(sf.choice() == 1);
    CHECK(!out.start_seq);
    // No way round: a direction that repeats while held stays at its end.
    for (uint32_t key : {ntr::SaveFlowKeys::kRight, ntr::SaveFlowKeys::kDown}) {
        in.pressed = key, sf.step(in);
        CHECK(sf.choice() == 1);
    }
    for (uint32_t key : {ntr::SaveFlowKeys::kLeft, ntr::SaveFlowKeys::kUp, ntr::SaveFlowKeys::kUp}) {
        in.pressed = key, sf.step(in);
        CHECK(sf.choice() == 0);
    }
    in.pressed = ntr::SaveFlowKeys::kRight, sf.step(in);

    in.pressed = ntr::SaveFlowKeys::kA;
    out = sf.step(in);
    CHECK(!out.start_seq);
    CHECK(sf.state() == ntr::SaveFlow::State::Idle);

    // Request again and cancel with B.
    sf.request();
    in.pressed = ntr::SaveFlowKeys::kB;
    out = sf.step(in);
    CHECK(sf.state() == ntr::SaveFlow::State::Idle);
    CHECK(!out.start_seq);

    // Request again and cancel via tap on Cancel button.
    sf.request();
    in = {};
    in.tap = true;
    in.tap_choice = 1;
    out = sf.step(in);
    CHECK(sf.state() == ntr::SaveFlow::State::Idle);
    CHECK(!out.start_seq);

    // Escape / Android Back cancels Confirm cleanly.
    sf.request();
    in = {};
    in.cancel = true;
    out = sf.step(in);
    CHECK(sf.state() == ntr::SaveFlow::State::Idle);
}

void test_quit_question() {
    ntr::SaveFlow sf;
    ntr::SaveFlow::In a, left, b;
    a.pressed = ntr::SaveFlowKeys::kA, left.pressed = ntr::SaveFlowKeys::kLeft, b.pressed = ntr::SaveFlowKeys::kB;
    // It starts on Cancel: A keeps playing.
    sf.request_quit(true);
    CHECK(sf.dialog_open() && sf.choice() == 1 && std::string(sf.yes()) == "Quit");
    CHECK(!sf.step(a).quit && !sf.active());
    // Chosen, then A: leaves, and nothing is saved by the game.
    sf.request_quit(true);
    CHECK(!sf.step(left).quit && sf.choice() == 0);
    auto out = sf.step(a);
    CHECK(out.quit && !out.start_seq && !sf.active() && !sf.step(a).quit);
    sf.request_quit(false);
    CHECK(!sf.step(b).quit && !sf.active());
    // Taps: beside the buttons nothing, Cancel closes, Quit leaves.
    ntr::SaveFlow::In t;
    t.tap = true;
    sf.request_quit(false);
    CHECK(!sf.step(t).quit && sf.dialog_open());
    t.tap_choice = 1;
    CHECK(!sf.step(t).quit && !sf.active());
    sf.request_quit(false);
    t.tap_choice = 0;
    CHECK(sf.step(t).quit);
    // Then Save asks its own question again.
    sf.request();
    CHECK(sf.choice() == 0 && std::string(sf.yes()) == "Save" && sf.step(a).start_seq);
    // Not while a save is running.
    sf.request_quit(true);
    CHECK(sf.running());
}

void test_happy_path_save_complete() {
    ntr::SaveFlow sf;
    sf.request();

    // Tap Save button directly.
    ntr::SaveFlow::In in;
    in.tap = true;
    in.tap_choice = 0;
    auto out = sf.step(in);
    CHECK(out.start_seq);
    CHECK(sf.state() == ntr::SaveFlow::State::Running);
    CHECK(sf.running());
    CHECK(sf.active());

    // Simulate TouchSeq running for 10 frames before on_save fires.
    in = {};
    in.seq_busy = true;
    for (int i = 0; i < 10; i++) {
        out = sf.step(in);
        CHECK(!out.finished);
        CHECK(!out.failed);
    }

    // on_save fires while seq is finishing.
    in.save_observed = true;
    out = sf.step(in);
    CHECK(sf.save_seen());
    CHECK(!out.finished);

    // Seq finishes; settle frames count down.
    in.save_observed = false;
    in.seq_busy = false;
    bool finished = false;
    for (int i = 0; i < ntr::SaveFlow::kSettleFrames + 2; i++) {
        out = sf.step(in);
        if (out.finished) {
            finished = true;
            break;
        }
    }
    CHECK(finished);
    CHECK(sf.state() == ntr::SaveFlow::State::Done);
    CHECK(sf.toast_visible());
    CHECK(std::string(sf.toast_text()) == "Saved!");

    // Toast counts down to Idle.
    for (int i = 0; i < ntr::SaveFlow::kToastFrames + 2; i++) sf.step(in);
    CHECK(sf.state() == ntr::SaveFlow::State::Idle);
    CHECK(!sf.toast_visible());
}

void test_timeout_and_abort_recovery() {
    ntr::SaveFlow sf;
    sf.request();
    ntr::SaveFlow::In in;
    in.pressed = ntr::SaveFlowKeys::kA;
    auto out = sf.step(in);
    CHECK(out.start_seq);

    sf.set_timeout_frames(5);
    in = {};
    in.seq_busy = true;
    bool failed = false;
    for (int i = 0; i < 10; i++) {
        out = sf.step(in);
        if (out.failed) {
            CHECK(out.cancel_seq);
            failed = true;
            break;
        }
    }
    CHECK(failed);
    CHECK(sf.state() == ntr::SaveFlow::State::Failed);
    CHECK(sf.toast_visible());

    // Abort while running cancels cleanly.
    sf.request();
    in = {};
    in.pressed = ntr::SaveFlowKeys::kA;
    sf.step(in);
    CHECK(sf.running());
    out = sf.abort();
    CHECK(out.cancel_seq);
    CHECK(out.failed);
    CHECK(sf.state() == ntr::SaveFlow::State::Idle);
}

void test_request_ignored_while_running() {
    ntr::SaveFlow sf;
    sf.request();
    ntr::SaveFlow::In in;
    in.pressed = ntr::SaveFlowKeys::kA;
    sf.step(in);
    CHECK(sf.running());

    sf.request();
    CHECK(sf.running());
}

void test_game_never_asked() {
    ntr::SaveFlow sf;
    sf.request();
    ntr::SaveFlow::In in;
    in.pressed = ntr::SaveFlowKeys::kA;
    sf.step(in);
    in = {};
    in.failed = true;
    const auto out = sf.step(in);
    CHECK(out.failed && out.cancel_seq);
    CHECK(sf.state() == ntr::SaveFlow::State::Failed);
}

using Errand = ntr::BarErrand;

void test_errand_save() {
    Errand e;
    Errand::In in;
    CHECK(e.step(in).did == Errand::Did::Nothing && !e.active());
    e.start(Errand::Kind::Save);
    in.seq_busy = true;  // the taps on the bar still play: answers are not looked at
    in.answers = true, in.yes_x = 204, in.yes_y = 110, in.message = true;
    for (int i = 0; i < 400; i++) CHECK(e.step(in).did == Errand::Did::Nothing);
    in.seq_busy = false;
    Errand::Out out;
    int n = 0;
    while ((out = e.step(in)).did == Errand::Did::Nothing && n < 100) n++;
    CHECK(out.did == Errand::Did::Tap && out.x == 204 && out.y == 110);
    CHECK(n == Errand::kRest - 1);
    // The tap came too soon and the question is still up: once more.
    n = 0;
    while ((out = e.step(in)).did == Errand::Did::Nothing && n < 100) n++;
    CHECK(out.did == Errand::Did::Tap && out.x == 204 && n == Errand::kAgain - 1);
    // Between its messages the game shows none for a moment: not over yet.
    in.answers = false, in.message = false;
    for (int i = 0; i < Errand::kGone * 2; i++) CHECK(e.step(in).did == Errand::Did::Nothing);
    in.message = true, in.saved = true;
    n = 0;
    while ((out = e.step(in)).did == Errand::Did::Nothing && n < 100) n++;
    CHECK(out.did == Errand::Did::Tap);  // "Save complete.": turned
    in.message = false;
    n = 0;
    while ((out = e.step(in)).did == Errand::Did::Nothing && n < 100) n++;
    CHECK(out.did == Errand::Did::Finished && !e.active());

    // Nothing changed since the last save: the game says so without a write, and its message is turned all the same.
    e.start(Errand::Kind::Save);
    in = {}, in.answers = in.message = true, in.yes_x = 204, in.yes_y = 110;
    for (int i = 0; i < Errand::kRest; i++) out = e.step(in);
    CHECK(out.did == Errand::Did::Tap);
    in.answers = false;
    n = 0;
    while ((out = e.step(in)).did == Errand::Did::Nothing && n < 200) n++;
    CHECK(out.did == Errand::Did::Tap && out.x == 128);
    in.message = false;
    n = 0;
    while ((out = e.step(in)).did == Errand::Did::Nothing && n < 200) n++;
    CHECK(out.did == Errand::Did::Finished);
}

void test_errand_potion_and_lost() {
    Errand e;
    Errand::In in;
    in.answers = true, in.yes_x = 204, in.yes_y = 110;
    e.start(Errand::Kind::Potion);
    Errand::Out out;
    for (int i = 0; i < Errand::kRest; i++) out = e.step(in);
    CHECK(out.did == Errand::Did::Tap);
    in.answers = false;
    for (int i = 0; i < Errand::kGone; i++) out = e.step(in);
    CHECK(out.did == Errand::Did::Finished && !e.active());
    in.answers = true;
    // Full hearts: the question is the player's, never answered.
    e.start(Errand::Kind::Potion, false);
    CHECK(e.step(in).did == Errand::Did::Finished && !e.active());
    // No question: given up.
    in = {};
    e.start(Errand::Kind::Save);
    int n = 0;
    while ((out = e.step(in)).did == Errand::Did::Nothing && n < 1000) n++;
    CHECK(out.did == Errand::Did::Lost && !e.active());
}

}  // namespace

int main() {
    test_confirm_and_cancel();
    test_quit_question();
    test_happy_path_save_complete();
    test_timeout_and_abort_recovery();
    test_request_ignored_while_running();
    test_game_never_asked();
    test_errand_save();
    test_errand_potion_and_lost();
    if (g_failures == 0) std::printf("test_save_flow: PASS\n");
    return g_failures ? 1 : 0;
}
