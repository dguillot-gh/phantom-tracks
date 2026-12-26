// Native Save confirmation & supervised DS save-sequence state machine (both PH and ST).
// Pure header-only logic with no SDL or GL dependencies (tested in engine/tests/test_save_flow.cpp).
//
// Flow:
//   Idle --request()--> Confirm ("Save your adventure? [Save] [Cancel]")
//   Confirm --A/Enter/tap Save--> Running (queues the game's Save -> Yes TouchSeq and waits for on_save / settle)
//   Confirm --B/Esc/Start/tap Cancel--> Idle (safe no-op)
//   (BarErrand, below, answers the game's own "Save your progress?" and turns its last message)
//   Running --on_save + settle frames--> Done ("Saved!" toast for kToastFrames)
//   Running --timeout / abort()--> Failed (toast shown briefly, then Idle)
//   Idle --request_quit()--> Confirm ("Quit the game? [Quit] [Cancel]", on Cancel) --Quit--> Idle, Out::quit
//
// Guarantees 100% authentic DS save files: the game's own Save -> Yes UI performs the SRAM write.
#pragma once

#include <cstdint>

namespace ntr {

// Key bitmasks matching runtime.hpp's ntr::Key (kept decoupled so this header stays standalone).
struct SaveFlowKeys {
    static constexpr uint32_t kA = 1u << 0;
    static constexpr uint32_t kB = 1u << 1;
    static constexpr uint32_t kStart = 1u << 3;
    static constexpr uint32_t kRight = 1u << 4;
    static constexpr uint32_t kLeft = 1u << 5;
    static constexpr uint32_t kUp = 1u << 6;
    static constexpr uint32_t kDown = 1u << 7;
};

// Pure state machine for the native Save confirmation dialog and completion toast.
class SaveFlow {
public:
    enum class State : uint8_t {
        Idle = 0,
        Confirm,  // Native modal open: "Save your adventure? [Save] [Cancel]"
        Running,  // Supervised DS Save -> Yes TouchSeq running; waiting for save commit
        Done,     // "Saved!" toast displaying
        Failed,   // Timed out or aborted; brief notice displaying
    };

    struct In {
        uint32_t pressed = 0;       // DS key bits pressed this frame
        bool cancel = false;        // Escape / Android Back
        bool tap = false;           // Tap inside confirmation dialog (button index passed below)
        int tap_choice = -1;        // 0 = Save, 1 = Cancel, -1 = outside buttons
        bool seq_busy = false;      // true while TouchSeq is still playing
        bool save_observed = false; // true on frame when host on_save() fired
        bool failed = false;        // the game never asked its question (BarErrand::Did::Lost)
    };

    struct Out {
        bool start_seq = false;     // edge: host should queue the DS Save -> Yes TouchSeq now
        bool cancel_seq = false;    // edge: host should cancel the TouchSeq (abort/timeout)
        bool finished = false;      // edge: save completed cleanly
        bool failed = false;        // edge: save timed out or aborted
        bool quit = false;          // edge: the player chose Quit
    };

    static constexpr int kDefaultTimeoutFrames = 900;  // ~15 s at 60 fps (the game's own save takes 4-5 s)
    static constexpr int kSettleFrames = 30;           // ~0.5 s after on_save() fires
    static constexpr int kToastFrames = 120;           // ~2 s at 60 fps
    static constexpr int kFailToastFrames = 150;       // ~2.5 s at 60 fps

    // Open the confirmation dialog (from Idle, Done, or Failed).
    // Default choice is 0 (Save) so A confirms quickly, Right goes to Cancel.
    void request() {
        if (state_ == State::Confirm || state_ == State::Running) return;
        state_ = State::Confirm;
        quitting_ = false;
        choice_ = 0;
        timer_ = 0;
        save_seen_ = false;
        settle_ = 0;
    }

    // The same question for leaving the game, on Cancel: A twice does not leave by accident. `keeps_place`: Continue
    // will bring the player back here.
    void request_quit(bool keeps_place) {
        if (state_ == State::Confirm || state_ == State::Running) return;
        request();
        quitting_ = true, keeps_place_ = keeps_place;
        choice_ = 1;
    }

    // Force-cancel from any state (e.g., scene change, game reset, quit).
    Out abort() {
        Out out;
        if (state_ == State::Running) {
            out.cancel_seq = true;
            out.failed = true;
        }
        state_ = State::Idle;
        choice_ = 0;
        timer_ = 0;
        save_seen_ = false;
        settle_ = 0;
        return out;
    }

    // Advance one frame.
    Out step(const In& in) {
        Out out;
        switch (state_) {
            case State::Idle:
                return out;

            case State::Confirm:
                if (in.cancel || (in.pressed & (SaveFlowKeys::kB | SaveFlowKeys::kStart))) {
                    state_ = State::Idle;
                    return out;
                }
                // (Save, then Cancel, no way round: a direction held stays at its end)
                if (in.pressed & (SaveFlowKeys::kLeft | SaveFlowKeys::kUp)) choice_ = 0;
                else if (in.pressed & (SaveFlowKeys::kRight | SaveFlowKeys::kDown)) choice_ = 1;
                if (quitting_) {
                    if (in.tap && (in.tap_choice == 0 || in.tap_choice == 1)) choice_ = in.tap_choice;
                    else if (!(in.pressed & SaveFlowKeys::kA)) return out;
                    out.quit = choice_ == 0;
                    state_ = State::Idle;
                    return out;
                }
                if (in.tap && (in.tap_choice == 0 || in.tap_choice == 1)) {
                    choice_ = in.tap_choice;
                    if (choice_ == 0) {
                        state_ = State::Running;
                        timer_ = kDefaultTimeoutFrames;
                        save_seen_ = false;
                        settle_ = 0;
                        out.start_seq = true;
                    } else {
                        state_ = State::Idle;
                    }
                    return out;
                }
                if (in.pressed & SaveFlowKeys::kA) {
                    if (choice_ == 0) {
                        state_ = State::Running;
                        timer_ = kDefaultTimeoutFrames;
                        save_seen_ = false;
                        settle_ = 0;
                        out.start_seq = true;
                    } else {
                        state_ = State::Idle;
                    }
                    return out;
                }
                return out;

            case State::Running:
                if (in.cancel || (in.failed && !save_seen_)) {
                    state_ = State::Failed;
                    timer_ = kFailToastFrames;
                    out.cancel_seq = true;
                    out.failed = true;
                    return out;
                }
                if (in.save_observed) {
                    save_seen_ = true;
                    settle_ = kSettleFrames;
                }
                if (save_seen_ && !in.seq_busy) {
                    if (--settle_ <= 0) {
                        state_ = State::Done;
                        timer_ = kToastFrames;
                        out.finished = true;
                        return out;
                    }
                }
                if (--timer_ <= 0) {
                    state_ = State::Failed;
                    timer_ = kFailToastFrames;
                    out.cancel_seq = true;
                    out.failed = true;
                    return out;
                }
                return out;

            case State::Done:
            case State::Failed:
                if (--timer_ <= 0) state_ = State::Idle;
                return out;
        }
        return out;
    }

    State state() const { return state_; }
    bool active() const { return state_ == State::Confirm || state_ == State::Running; }
    bool dialog_open() const { return state_ == State::Confirm; }
    bool running() const { return state_ == State::Running; }
    bool toast_visible() const { return state_ == State::Done || state_ == State::Failed; }
    bool save_seen() const { return save_seen_; }
    int choice() const { return choice_; }  // 0 = Save (or Quit), 1 = Cancel
    const char* question() const { return quitting_ ? "Quit the game?" : "Save your adventure?"; }
    const char* detail() const {
        return !quitting_ ? "" : keeps_place_ ? "You can pick up from here next time." : "Your last save is kept.";
    }
    const char* yes() const { return quitting_ ? "Quit" : "Save"; }
    int timer() const { return timer_; }
    const char* toast_text() const {
        if (state_ == State::Done) return "Saved!";
        if (state_ == State::Failed) return "Not saved";
        return "";
    }

    void set_timeout_frames(int frames) {
        if (state_ == State::Running && frames > 0) timer_ = frames;
    }

private:
    State state_ = State::Idle;
    bool quitting_ = false, keeps_place_ = false;
    int choice_ = 0;
    int timer_ = 0;
    bool save_seen_ = false;
    int settle_ = 0;
};

// What the player asked for that the game asks about first: its Save ("Save your progress?") and its potions ("Drink the
// potion?"). The button on the game's bar is tapped by the frontend (start() after it); this answers Yes where the game
// shows it - the answers' own boxes, never a fixed place - and, for the save, turns the "Save complete." after it. So the
// save, the hearts a potion gives, its sound and its picture are all the game's.
class BarErrand {
public:
    enum class Kind : uint8_t { None, Save, Potion };
    enum class Did : uint8_t { Nothing, Tap, Finished, Lost };  // Tap: at x, y. Lost: no question in time
    static constexpr int kPatience = 300;   // frames for the question to come up
    static constexpr int kRest = 20;        // frames the answers are up before the tap
    static constexpr int kAgain = 45;       // frames they are still up after it, before another: it came too soon
    static constexpr int kTurn = 30;        // frames between two taps on the last message
    static constexpr int kGone = 20;        // frames with no message: it is over
    static constexpr int kUnsaved = 75;     // ... with no write seen (Phantom Hourglass writes nothing if nothing changed)

    struct In {
        bool seq_busy = false;     // the taps still play
        bool answers = false;      // the game shows answers now, the first (Yes) at yes_x, yes_y
        int yes_x = 0, yes_y = 0;  // DS pixels
        bool message = false;      // a message box is up
        bool saved = false;        // the save was written (since start)
    };
    struct Out {
        Did did = Did::Nothing;
        int x = 0, y = 0;
    };

    // `answer`: false leaves the question to the player (a potion with full hearts).
    void start(Kind kind, bool answer = true) { *this = BarErrand{}, kind_ = kind, answer_ = answer; }
    void cancel() { *this = BarErrand{}; }
    bool active() const { return kind_ != Kind::None; }
    Kind kind() const { return kind_; }

    Out step(const In& in) {
        if (kind_ == Kind::None) return {};
        if (!answered_) {
            if (in.seq_busy) return {};
            if (!in.answers) {
                rest_ = 0;
                if (++waited_ < kPatience) return {};
                return end(Did::Lost);
            }
            if (!answer_) return end(Did::Finished);
            if (++rest_ < kRest) return {};
            answered_ = true, rest_ = waited_ = 0;
            return {Did::Tap, in.yes_x, in.yes_y};
        }
        if (in.answers && !in.saved) {
            if (in.seq_busy || ++rest_ < kAgain) return {};
            rest_ = 0;
            return {Did::Tap, in.yes_x, in.yes_y};
        }
        if (kind_ == Kind::Potion) return in.seq_busy || ++waited_ < kGone ? Out{} : end(Did::Finished);
        if (in.seq_busy) return {};
        if (!in.message) return ++waited_ < (in.saved ? kGone : kUnsaved) ? Out{} : end(Did::Finished);
        waited_ = 0;
        if (++rest_ < (in.saved ? kTurn : kUnsaved)) return {};
        rest_ = 0;
        return {Did::Tap, 128, 170};  // (on the message)
    }

private:
    Out end(Did did) {
        cancel();
        return {did, 0, 0};
    }
    Kind kind_ = Kind::None;
    bool answer_ = true, answered_ = false;
    int rest_ = 0, waited_ = 0;
};

}  // namespace ntr
