#pragma once
#include <cstdint>
#include "studio_graphics.h"

namespace buzz_pc {
// Compare consecutive game frames, never paused redraws. A single stall or
// a scene transition must not demote a profile.
struct StudioCalibration {
    using Profile = buzz::StudioProfile;
    Profile choice = Profile::quality;
    unsigned target = 60;
    uint64_t previous = 0, last_frame = 0, warmup = 0, elapsed = 0;
    unsigned samples = 0, slow = 0, bad = 0, good = 0;
    bool confirmed = false;

    void restart() {
        previous = warmup = elapsed = 0;
        samples = slow = bad = good = 0;
    }
    // Returns true once per new decision. Keep monitoring heavier scenes.
    bool sample(uint64_t ms, uint64_t frame, bool playing) {
        if (!playing) { restart(); return false; }
        if (previous && frame == last_frame) return false;
        const auto dt = ms - previous;
        if (!previous || frame != last_frame + 1 || !dt || dt > 250) restart();
        previous = ms;
        last_frame = frame;
        if (warmup < 3000) { warmup += dt <= 250 ? dt : 0; return false; }
        elapsed += dt;
        ++samples;
        if (dt * target > 1250) ++slow;
        if (elapsed < 2000) return false;
        const bool overloaded = samples * 1000 < elapsed * target * 0.92 || slow * 10 > samples;
        bad = overloaded ? bad + 1 : 0;
        good = overloaded ? 0 : good + 1;
        samples = slow = 0;
        elapsed = 0;
        if (bad >= 3 && choice != Profile::performance) {
            choice = choice == Profile::quality ? Profile::balanced : Profile::performance;
            restart();
            confirmed = true;
            return true;
        }
        if (!confirmed && good >= 3) { confirmed = true; return true; }
        return false;
    }
};

// Counts game frames, not host redraws (e.g. the paused settings menu).
// Call only while visible; no clocks, readbacks or profiling in the off path.
class PerformanceSample {
    uint64_t start_ms_=0,first_frame_=0,last_frame_=0;
    bool started_=false;
public:
    double fps=0;
    bool ready=false;
    void reset(){*this=PerformanceSample{};}
    void update(uint64_t now_ms,uint64_t frame,bool paused) {
        if(paused){reset();return;}
        if(!started_||now_ms<start_ms_||frame<last_frame_) {
            start_ms_=now_ms;first_frame_=last_frame_=frame;started_=true;ready=false;return;
        }
        last_frame_=frame;
        if(now_ms-start_ms_>=500) {
            fps=double(frame-first_frame_)*1000.0/double(now_ms-start_ms_);
            ready=true;start_ms_=now_ms;first_frame_=frame;
        }
    }
};
}
