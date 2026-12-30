/* Synthetic Android trace, no Vulkan loader or game data required. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>
#include <vulkan/vulkan_core.h>
#include "../port/vulkan_startup_trace.h"

static char sample[560];
static int calls;
static VkResult stalled(void)
{
    ++calls;
    assert(!buzz_vk_startup_snapshot(sample, sizeof sample));
    assert(strstr(sample,"draws=4 ") && strstr(sample,"pipeline=0/1 "));
    return VK_SUCCESS;
}

int main(void)
{
    VkPhysicalDeviceProperties gpu = {.vendorID=0x13b5, .deviceID=12, .driverVersion=4};
    buzz_trace_device(&gpu, 0);
    buzz_trace_complete(1, 4, 1000000000);
    assert(BUZZ_TRACE_CALL(BUZZ_PIPE, stalled()) == VK_SUCCESS);
    assert(calls == 1);
    assert(BUZZ_TRACE_CALL(BUZZ_FENCE, VK_ERROR_DEVICE_LOST) == VK_ERROR_DEVICE_LOST);
    assert(!buzz_vk_startup_snapshot(sample, sizeof sample));
    assert(strstr(sample,"gpu=13b5/000c") && strstr(sample,"errors=1 last=fence/-4"));
    assert(strstr(sample,"pipeline=1/0 ") && strstr(sample,"fence=1/0 "));
    buzz_trace_complete(2, 2758, 3200000000ull);
    buzz_trace_presented(VK_ERROR_OUT_OF_DATE_KHR, 2, 2758);
    assert(!buzz_trace.detailed && !buzz_trace.accepted);
    buzz_trace_presented(VK_SUCCESS, 2, 2758);
    buzz_trace_presented(VK_SUCCESS, 2, 2758); /* redisplay */
    buzz_trace_presented(VK_SUBOPTIMAL_KHR, 3, 500);
    assert(!buzz_vk_startup_snapshot(sample, sizeof sample));
    assert(strstr(sample,"studio=2 prevDraws=4 gapMs=2200"));
    buzz_trace_presented(VK_SUCCESS, 4, 51);
    assert(buzz_vk_startup_snapshot(sample, sizeof sample));
    assert(strstr(sample,"accepted=4 studio=3 "));
    assert(BUZZ_TRACE_CALL(BUZZ_FENCE, ++calls) == 2);
    assert(buzz_trace.calls[BUZZ_FENCE] == 1 && calls == 2);
    char tiny[2];
    assert(buzz_vk_startup_snapshot(tiny, sizeof tiny) && !tiny[1]);
    puts("PASS: pending pipeline, device loss, 4-draw gap, rejected and repeated presents, sampler stop");
    return 0;
}
