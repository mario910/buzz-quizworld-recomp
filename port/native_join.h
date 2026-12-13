#pragma once
// Ordered slot join for the job-list manager (EU 1.00 0x269C08, US 1.00
// 0x26A4D0, 1.02 0x26C030: the same function relinked).
//
// The game joins a slot's lap by waiting on bit 0 of the slot's completion
// flag (slot + 0x600, auto clear) and only then taking the manager mutex to
// retire the lap and clear the slot's in-flight bytes (0x790/0x791). The
// dependency setup (0x269828) runs under that mutex: for a producer still
// marked in flight it TryWaits the same bit and, finding none, registers the
// consumer on the producer's bit in the per-frame flag. A join that consumed
// the bit but has not yet taken the mutex makes the producer look in flight
// with no completion pending, while its frame-flag bit was already delivered
// with nobody registered, so the consumer waits forever (the intermittent
// boot hang on Android: the joining thread is preempted inside that window,
// which on a PS3 is a few instructions).
//
// The replacement waits for the bit without consuming it, takes the mutex,
// re-checks the slot, then consumes the bit, retires and clears the slot in
// one critical section, so the dependency setup never sees the half state.
#include <chrono>
#include <thread>

extern "C" int ps3_spurs_try_busy_native(uint32_t flag);

// Wait until bit 0 of `flag` is set, without consuming it. False when the
// non-consuming probe is unavailable (the caller then keeps the original order).
static bool buzz_join_wait_set(uint32_t flag)
{
    for (unsigned spin = 0;; ++spin) {
        const int busy = ps3_spurs_try_busy_native(flag);  // also pumps GCM callbacks
        if (busy == 0) return true;
        if (busy < 0) return false;
        if (spin < 64) std::this_thread::yield();
        else std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
}
