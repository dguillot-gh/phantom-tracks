// Frame timing (performance) log, for bug reports about slowdowns.
//
// Every frame's time is split into what took it: the game's own code (game), melonDS's drawing work on the CPU
// (render: its 3D and 2D renderers, timed only with the Performance log on), our final picture (draw), handing it to
// the GPU (swap: a long swap means the GPU is behind) and the wait for the frame's time to come (wait). Each second
// one summary line is made: frames, average and worst of each part, frames that came late, how full the sound
// buffer ran (and whether it ran dry), the renderer and whether a cutscene was on (the game's HUD gone).
//
// Always: the last two minutes of those lines are kept and written to <data>/perf.txt every few seconds, so every
// bug report has them (bug_report.cpp, BugReport.java). With the Performance log on (a developer option in the PC and
// Android launchers, --perf-log, perf_log=1 in settings.ini) the lines also go to log.txt as they are made, with one
// line for each slow frame, and melonDS's render time is measured. On Android, when eglGetFrameTimestampsANDROID is
// available, each summary line also counts how many pictures were shown for 1, 2, or 3+ display refreshes.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace ntr::perf {

// One frame's times, in milliseconds.
struct Frame {
    double game = 0;      // the game's code (the emulation, less melonDS's rendering when that is measured)
    double render = 0;    // melonDS's 3D and 2D rendering on the CPU (Performance log on only)
    double draw = 0;      // the frontend's picture, before the swap
    double swap = 0;      // SDL_GL_SwapWindow
    double wait = 0;      // the pacing's wait for the next frame's time
    double total = 0;     // from the end of the last frame's wait to the end of this one's
    bool late = false;    // this frame ended after its time had passed
};

// How many displayed pictures stayed on screen for 1, 2, or 3+ display refreshes (Android, Performance log on).
struct PresentHolds {
    int one = 0;
    int two = 0;
    int three_plus = 0;

    int total() const { return one + two + three_plus; }
};

// Counts how many display refreshes each picture was shown for, from consecutive real presentation timestamps
// (eglGetFrameTimestampsANDROID). Never estimates: invalid times, gaps, or unavailable timestamps produce no counts.
class HoldCounter {
public:
    static constexpr int64_t kMaxDeltaNs = 500'000'000;  // > 0.5 s is a pause/gap, not a 3+ refresh hold

    void record(int64_t present_ns, int64_t refresh_ns) {
        if (present_ns <= 0 || refresh_ns <= 0) {
            gap();
            return;
        }
        if (!has_last_) {
            last_ns_ = present_ns;
            has_last_ = true;
            return;
        }
        const int64_t delta = present_ns - last_ns_;
        last_ns_ = present_ns;
        if (delta <= 0 || delta > kMaxDeltaNs) return;
        const int64_t refreshes = (delta + refresh_ns / 2) / refresh_ns;
        if (refreshes <= 0) return;
        if (refreshes == 1) counts_.one++;
        else if (refreshes == 2) counts_.two++;
        else counts_.three_plus++;
    }

    // Break continuity (e.g. a missing/invalid timestamp, surface reset, or pause).
    void gap() { has_last_ = false; }

    // Return the counts accumulated so far and clear the buckets (preserving the last timestamp across seconds).
    PresentHolds take() {
        const PresentHolds out = counts_;
        counts_ = {};
        return out;
    }

    const PresentHolds& counts() const { return counts_; }

    void reset() {
        has_last_ = false;
        last_ns_ = 0;
        counts_ = {};
    }

private:
    bool has_last_ = false;
    int64_t last_ns_ = 0;
    PresentHolds counts_{};
};

// Formats refresh-hold counts for a summary line, or "" when no real counts were recorded.
std::string format_holds(const PresentHolds& h);

// The detailed log (the developer option): summaries and slow frames to the log too, and render timing.
void set_enabled(bool on);
bool enabled();

// The data folder (perf.txt) and a line saying what runs (written at the top of perf.txt).
void start(const std::filesystem::path& data_dir, const std::string& about);

// What is on screen: the renderer and its settings, and whether a cutscene is playing. Shown in each summary.
void set_context(const std::string& renderer, bool cutscene);

// The sound queue when the game handed over a frame's sound (ms queued), and whether that frame's sound was dropped
// (the queue was full: the output had fallen behind).
void audio(double queued_ms, bool dropped);

// Android (Performance log on): feed real eglGetFrameTimestampsANDROID presentation timestamps and refresh interval.
void present_time(int64_t present_ns, int64_t refresh_ns);
void present_gap();

// Once a frame, from the game thread, after the frame's wait. Not while paused, unpaced or fast-forwarding.
void frame(const Frame& f);

// Writes perf.txt now (quitting, or before a bug report).
void flush();

}  // namespace ntr::perf
