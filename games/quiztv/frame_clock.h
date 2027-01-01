#pragma once
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include "../../port/framework/renderer/rsx_idle_wait.h"
#include "../../port/framework/renderer/vblank_clock.h"
#include "../../port/framework/desktop_pause.h"

extern "C" void rsx_vulkan_backend_redisplay(void);

extern "C" void* cellGcm_fifo_kick_event();

#ifdef QUIZTV_FIFO
extern "C" int buzz_gcm_fifo_ready();
extern "C" int tv_park_state();
extern "C" int tv_park_arm();
extern "C" void tv_park_disarm();
extern "C" uint32_t tv_take_park_signals();
#endif

// Only the frame thread touches this state. Keep profiling off during play.
struct TvFrameClock {
    static uint64_t now() {
        using namespace std::chrono;
        return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
    }
    static bool enabled(const char* key) {
        const char* value = getenv(key);
        return !value || *value != '0';
    }
    const bool early = enabled("QUIZTV_EARLY_FLIP");
    const bool kick = enabled("GCM_FIFO_KICK");
    const bool profile = getenv("QUIZTV_FRAME_PROFILE") != nullptr;
    unsigned idle_us = 500;
    const bool retry_park = enabled("QUIZTV_PARK_RETRY");
    const bool notify = enabled("QUIZTV_GCM_NOTIFY");
    unsigned parks = 0, ready = 0, armed = 0;
    uint64_t epoch = now(), idle = 0, fifo = 0, display = 0;
    uint64_t peakWait = 0, peakDrain = 0, peakPresent = 0;
    unsigned drains = 0, waits = 0, frames = 0;
    buzz::RsxIdleWait timer;

    TvFrameClock() {
        if (const char* value = getenv("QUIZTV_IDLE_US")) {
            char* end = nullptr;
            unsigned long us = strtoul(value,&end,10);
            if (end != value && !*end && us <= 4000) idle_us = unsigned(us);
        }
        fprintf(stderr,"[tv-clock] early=%d idle_us=%u profile=%d\n",early,idle_us,profile);
    }

    void wait(uint64_t deadline) {
        const uint64_t start = now();
        uint64_t ns = deadline > start ? deadline-start : 0;
        if (ns > idle_us*1000ull) ns = idle_us*1000ull;
#ifdef QUIZTV_FIFO
        bool waiting = false;
        // GET != PUT alone could mean a blocked semaphore or parked jump.
        // Only a previously completed drain admits this readiness shortcut.
        if (ns && buzz_gcm_fifo_ready()) ns = 0;
        // A self-jump can be replaced without a PUT kick. Briefly watch
        // just that word, then sleep on the normal event with a short cap.
        if (ns && retry_park) {
            int state = tv_park_state();
            if (state) {
                ++parks;
                const uint64_t spin = notify && kick ? 12000 : 32000;
                const uint64_t stop = start + (ns < spin ? ns : spin);
                while (state == 1 && now() < stop) {
                    for (int i = 0; i < 12; ++i) YieldProcessor();
                    state = tv_park_state();
                }
                const uint64_t elapsed = now() - start;
                ns = ns > elapsed ? ns - elapsed : 0;
                // A producer can also consume the token during the spin.
                // Retry the walker immediately in either case.
                if (state != 1) { ++ready; ns = 0; }
                else {
                    if (ns > 80000) ns = 80000;
                    if (ns && state == 1 && notify && kick) {
                        waiting = tv_park_arm() != 0;
                        if (waiting) ++armed;
                        else ns = 0;
                    }
                }
            }
        }
#endif
        HANDLE event = kick ? (HANDLE)cellGcm_fifo_kick_event() : nullptr;
        if (timer.wait(event,ns,true) == buzz::RsxIdleWait::Result::fallback)
            cellGcm_fifo_kick_wait(unsigned((ns+999999)/1000000));
#ifdef QUIZTV_FIFO
        if (waiting) tv_park_disarm();
#endif
        if (profile) {
            const auto dt = now()-start;
            idle += dt;
            if (dt > peakWait) peakWait = dt;
            ++waits;
        }
    }

    void drain() {
        const uint64_t start = profile ? now() : 0;
        cellGcm_rsx_process_fifo();
        if (profile) {
            const auto dt = now()-start;
            fifo += dt;
            if (dt > peakDrain) peakDrain = dt;
            ++drains;
        }
    }

    void present() {
        const uint64_t start = profile ? now() : 0;
        rsx_backend_present();
        if (early) cellGcmTickFlip();
        if (!profile) return;
        const uint64_t end = now();
        display += end-start;
        if (end-start > peakPresent) peakPresent = end-start;
        ++frames;
        if (end-epoch < 1000000000) return;
        fprintf(stderr,"[tv-clock] dt=%.3f frames=%u idle=%.3f fifo=%.3f display=%.3f waits=%u drains=%u\n",
            (end-epoch)*1e-6,frames,idle*1e-6,fifo*1e-6,display*1e-6,waits,drains);
#ifdef QUIZTV_FIFO
        fprintf(stderr,"[tv-dma] park_signals=%u\n",tv_take_park_signals());
#endif
        fprintf(stderr,"[tv-park] checked=%u changed=%u armed=%u\n",parks,ready,armed);
        parks=ready=armed=0;
        if (peakWait >= 10000000 || peakDrain >= 50000000 || peakPresent >= 50000000)
            fprintf(stderr,"[tv-peak] wait_ms=%.3f drain_ms=%.3f present_ms=%.3f\n",
                    peakWait*1e-6,peakDrain*1e-6,peakPresent*1e-6);
        peakWait=peakDrain=peakPresent=0;
        epoch=end;
        frames=waits=drains=0;
        idle=fifo=display=0;
    }
};
static TvFrameClock& tv_clock() {
    static TvFrameClock clock;
    return clock;
}
