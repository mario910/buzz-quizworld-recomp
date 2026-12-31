# Match Quiz World's Vulkan completion order and rational vblank cadence.
tv_replace("static void present_guest_frame(void)
{
    rsx_backend_present();" [=[#include "frame_clock.h"
static void present_guest_frame(void)
{
    tv_clock().present();]=])
tv_replace("    ULONGLONG next_tick = GetTickCount64();" "    buzz::VblankClock vblank(TvFrameClock::now());")
tv_replace("        cellGcm_fifo_kick_wait(4);
        ULONGLONG now = GetTickCount64();" "        if (rsx_ok && buzz::desktop::pause_frame(vblank, rsx_backend_pump,
                [] { ps3_host_quit(\"window closed\"); }, rsx_vulkan_backend_redisplay,
                [](unsigned ms){ Sleep(ms); }, []{ return TvFrameClock::now(); })) continue;
        tv_clock().wait(vblank.deadline());
        const uint64_t now = TvFrameClock::now();")
tv_replace("(long long)(now - next_tick) >= 0" "vblank.due(now)")
tv_replace("next_tick += 16;" "vblank.advance();")
tv_replace("if (fired >= 240) next_tick = now;" "if (fired >= 240) vblank.reset(now);")
tv_replace("if (rsx_ok) cellGcm_rsx_process_fifo();" "if (rsx_ok) tv_clock().drain();")
tv_replace("            cellGcm_rsx_process_fifo();" "            tv_clock().drain();")
tv_replace("            if (fc != last_flip) {
                present_guest_frame();" "            if (fc != last_flip) {
                // Consume the flip just reached by the drain exactly once.
                cellGcm_take_flip_pending();
                present_guest_frame();")
