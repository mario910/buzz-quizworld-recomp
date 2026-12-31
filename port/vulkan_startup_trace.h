#pragma once
/* Android startup only. The diagnostic thread reads independent counters,
 * never the live Vulkan objects, guest memory or a renderer mutex. */
#include <stdint.h>
#include <stdio.h>
#include <stdatomic.h>

enum buzz_stage { BUZZ_VS, BUZZ_FS, BUZZ_PIPE, BUZZ_SUBMIT, BUZZ_FENCE,
                  BUZZ_ACQUIRE, BUZZ_PRESENT, BUZZ_STAGES };
static const char* const buzz_names[BUZZ_STAGES] =
    {"vs","fs","pipeline","submit","fence","acquire","present"};
static struct {
    atomic_uint pending[BUZZ_STAGES], calls[BUZZ_STAGES], errors, uploads;
    atomic_uint vendor, device, driver, bc, completed, draws, accepted, detailed;
    atomic_uint previous_draws, first_gap_ms;
    atomic_int last_result, last_stage;
    uint64_t previous_time;
    unsigned last_detail; /* only the presenter writes under present_mu */
} buzz_trace;

static int buzz_trace_active(void)
{
    return atomic_load_explicit(&buzz_trace.detailed, memory_order_relaxed) < 3;
}

static void buzz_trace_device(const VkPhysicalDeviceProperties* p, unsigned bc)
{
    buzz_trace.vendor = p->vendorID;
    buzz_trace.device = p->deviceID;
    buzz_trace.driver = p->driverVersion;
    buzz_trace.bc = bc;
}

static void buzz_trace_result(enum buzz_stage stage, int result)
{
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
        buzz_trace.last_stage = stage;
        buzz_trace.last_result = result;
        ++buzz_trace.errors;
    }
    ++buzz_trace.calls[stage];
    --buzz_trace.pending[stage];
}

/* NDK Clang statement expression. Preserve the return type and evaluate
 * the call exactly once, including when tracing has finished. */
#define BUZZ_TRACE_CALL(stage, call) __extension__ ({ \
    const int tracking = buzz_trace_active(); \
    if (tracking) ++buzz_trace.pending[stage]; \
    __auto_type status = (call); \
    if (tracking) buzz_trace_result(stage, (int)status); \
    status; \
})

static void buzz_trace_complete(unsigned frame, unsigned draws, uint64_t now)
{
    if (!buzz_trace_active()) return;
    if (buzz_trace.previous_time && draws > 50 && buzz_trace.draws <= 50 && !buzz_trace.detailed) {
        buzz_trace.previous_draws = buzz_trace.draws;
        buzz_trace.first_gap_ms = (unsigned)((now - buzz_trace.previous_time) / 1000000);
    }
    buzz_trace.previous_time = now;
    buzz_trace.draws = draws;
    buzz_trace.completed = frame;
}

static void buzz_trace_presented(VkResult result, unsigned frame, unsigned draws)
{
    if (!buzz_trace_active() || (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)) return;
    ++buzz_trace.accepted;
    if (draws > 50 && frame != buzz_trace.last_detail) {
        buzz_trace.last_detail = frame;
        ++buzz_trace.detailed;
    }
}

int buzz_vk_startup_snapshot(char* text, size_t capacity)
{
    unsigned detailed = buzz_trace.detailed;
    int error = buzz_trace.last_result;
    int length = snprintf(text, capacity,
        "gpu=%04x/%04x drv=%08x bc=%u completed=%u draws=%u accepted=%u studio=%u prevDraws=%u gapMs=%u uploads=%u errors=%u last=%s/%d",
        buzz_trace.vendor, buzz_trace.device, buzz_trace.driver, buzz_trace.bc,
        buzz_trace.completed, buzz_trace.draws, buzz_trace.accepted, detailed,
        buzz_trace.previous_draws, buzz_trace.first_gap_ms, buzz_trace.uploads,
        buzz_trace.errors, error ? buzz_names[buzz_trace.last_stage] : "-", error);
    for (unsigned i = 0; i < BUZZ_STAGES && length >= 0 && (size_t)length < capacity; ++i) {
        int n = snprintf(text + length, capacity - length, " %s=%u/%u", buzz_names[i],
                         buzz_trace.calls[i], buzz_trace.pending[i]);
        if (n < 0) break;
        length += n;
    }
    return detailed >= 3;
}
