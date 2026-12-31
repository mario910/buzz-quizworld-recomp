#pragma once
#include "ps3emu/host_controls.h"

namespace buzz::desktop {
// Keep pumping the window while the guest waits for the next vblank.
// Reset the clock so a long settings session never turns into catch-up ticks.
template<class Clock, class Pump, class Close, class Redisplay, class SleepMs, class Now>
bool pause_frame(Clock& clock, Pump pump, Close close, Redisplay redisplay, SleepMs sleep_ms, Now now) {
    if (!ps3_host_get_paused()) return false;
    if (pump() != 0) {
        close();
        return true;
    }
    redisplay();
    sleep_ms(16);
    clock.reset(now());
    return true;
}
}
