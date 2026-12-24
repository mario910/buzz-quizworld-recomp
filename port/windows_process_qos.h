#pragma once

#ifdef _WIN32
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// Windows 11 can ignore timeBeginPeriod(1) while the game is occluded.
// Keep the game's timer request independent of the optional HighQoS policy.
inline void buzz_configure_windows_qos()
{
    const char* option = std::getenv("BUZZ_WINDOWS_HIGH_QOS");
    const bool high = option && !std::strcmp(option, "1");
    const char* timer = std::getenv("BUZZ_WINDOWS_TIMER_RESOLUTION");
    const bool precise = !timer || std::strcmp(timer, "0") != 0;
    const auto kernel = GetModuleHandleW(L"kernel32.dll");
    const auto set_info = kernel ? reinterpret_cast<decltype(&SetProcessInformation)>(
        GetProcAddress(kernel, "SetProcessInformation")) : nullptr;
    PROCESS_POWER_THROTTLING_STATE policy{};
    policy.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    // Leave StateMask clear to disable only the selected throttles.
    const DWORD execution = high ? PROCESS_POWER_THROTTLING_EXECUTION_SPEED : 0;
    // Older SDKs don't name the Windows 11 timer flag.
    constexpr DWORD ignore_timer_resolution = 0x4;
    policy.ControlMask = execution | (precise ? ignore_timer_resolution : 0);
    const auto apply = [&] {
        return set_info && policy.ControlMask &&
               set_info(GetCurrentProcess(), ProcessPowerThrottling, &policy, sizeof(policy));
    };
    bool applied = apply();
    const bool timer_applied = precise && applied;
    if (!applied && precise && high) {
        // Windows 10 can still accept the original execution-speed policy.
        policy.ControlMask = execution;
        applied = apply();
    }
    std::fprintf(stderr, "[boot] Windows HighQoS=%s timer-resolution=%s\n",
                 high && applied ? "requested" : "system",
                 timer_applied ? "honor-request" : "system");
}
#endif
