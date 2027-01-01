#pragma once
#include <direct.h>
#include <string>
#ifndef BUZZ_WINDOW_NAME
#define BUZZ_WINDOW_NAME "Buzz! Quiz TV"
#endif

// Keep the SDK's explicit ELF invocation available for developer runs.
static bool quiz_tv_runtime() {
    wchar_t path[32768];
    const auto length = GetModuleFileNameW(nullptr, path, 32768);
    if (!length || length >= 32768) return false;
    auto separator = wcsrchr(path, L'\\');
    if (!separator) return false;
    *separator = 0;
    return _wchdir(path) == 0 && _wchdir(L"runtime") == 0;
}

static int quiz_tv_defaults(bool list) {
    static const char* const settings[] = {
        "PS3_VFS_ROOT=disc", "PS3_DEV_FLASH=dev_flash", "PS3_GAMEDATA_ROOT=.",
        "PS3_HDD0_ROOT=dev_hdd0", "PS3_HDD1_ROOT=dev_hdd1", "PS3_TITLE=" BUZZ_WINDOW_NAME, "PS3_VERBOSE=0",
        "PS3RECOMP_VK_WINDOW=1", "PS3RECOMP_VK_GUEST_PROGRAMS=1", "PS3RECOMP_RSX_ENGINE=dispatch",
        "QUIZTV_DEFER_FENCES=1",
#if !defined(BUZZ_LIFTED_ONLY) || defined(BUZZ_BRAIN_FP) || defined(BUZZ_MUSIC_FP)
        "QUIZTV_HOST_SCHEDULE=1",
#if !defined(BUZZ_MUSIC_FP)
        "QUIZTV_COMPLETION_POLL=1",
#endif
#ifdef BUZZ_MUSIC_FP
        "QUIZTV_EDGE_REGIONS=1",
#else
        "QUIZTV_EDGE_REGIONS=0",
#endif
#endif
#ifndef BUZZ_LIFTED_ONLY
        "BUZZ_IMAGE7=1", "QUIZTV_LOCALS=1", "QUIZTV_JOBS=1", "QUIZTV_GEOMETRY=1",
        "QUIZTV_ANIMATION=1", "QUIZTV_AUX=1", "QUIZTV_DRIVER=1", "BUZZ_SPU_JOB_RETURN=1",
        "QUIZTV_SKIN_SIMD=1", "QUIZTV_FAST_DESCRIPTORS=1",
        "QUIZTV_GCM_NOTIFY=1", "QUIZTV_EARLY_SUBMIT=1", "QUIZTV_BATCH_TRANSFERS=1",
        "QUIZTV_PRESENT_THREAD=0", "QUIZTV_PACKETS=1", "QUIZTV_PARK_RETRY=1", "QUIZTV_MIXED_GEOMETRY=1",
        "PS3RECOMP_GCM_PPU_PUT_KICK=1", "PS3RECOMP_GCM_SPU_PUT_KICK=1", "SPU_INTERP_UNLIFTED=1",
        "SPURS_GUARD_POLL_ONLY=0", "SPURS_JTS_WAKE=1", "SPURS_JTS_DMA_WAKE=1",
        "SPURS_JOB_ABI_MIN_IMAGE=32", "SPURS_JOB_CACHE_ENV=1", "SPURS_CHAIN_WORKERS=1",
        "SPURS_POOL_SPIN_US=50", "SPURS_MERGE_READY_LISTS=1", "SPURS_MERGE_EXTRA_IMAGES=39",
        "SPURS_JOB_LIST_WORKERS=4", "SPURS_JOB_LIST_IMAGE=34", "SPURS_JOB_LIST_EXTRA_IMAGES=39,32,36,37",
        "SPURS_JOB_LS_EXCHANGE=1", "SPURS_JOB_LS_PUBLISH=mbox", "SPURS_POOL_SEQUENCE=1",
#else
        "SPURS_JOB_LS_EXCHANGE=1", "SPURS_JOB_LS_PUBLISH=mbox",
#ifdef BUZZ_MUSIC_SPURS
        "SPURS_JOB_KERNEL_MIRROR=1", "GCM_SECOND_V=1",
#ifdef BUZZ_MUSIC_FP
        "QUIZTV_SKIN_SIMD=1",
        "QUIZTV_DRIVER=1", "QUIZTV_JOBS=1", "QUIZTV_LOCALS=1",
        "QUIZTV_GEOMETRY=1", "QUIZTV_ANIMATION=1", "QUIZTV_AUX=1",
        "SPURS_JOB_LIST_WORKERS=3", "SPURS_JOB_LIST_IMAGE=37", "SPURS_JOB_LIST_EXTRA_IMAGES=32",
        "SPURS_POOL_SPIN_US=50", "SPURS_POOL_SEQUENCE=1",
#endif
#elif defined(BUZZ_BRAIN_FP)
        "BUZZ_IMAGE7=1",
        "QUIZTV_DRIVER=1", "QUIZTV_SKIN_SIMD=1", "QUIZTV_JOBS=1", "QUIZTV_LOCALS=1",
        "QUIZTV_GEOMETRY=1", "QUIZTV_ANIMATION=1", "QUIZTV_AUX=1",
        // Mixed geometry requires the ordered DMA overlay. Keep adjacent
        // lists separate so their publication boundaries are preserved.
#ifdef BUZZ_ORDERED_EDGE
        "SPURS_JOB_LIST_WORKERS=4", "QUIZTV_MIXED_GEOMETRY=1",
#else
        "SPURS_JOB_LIST_WORKERS=2", "QUIZTV_MIXED_GEOMETRY=0",
#endif
        "SPURS_JOB_LIST_IMAGE=34", "SPURS_JOB_LIST_EXTRA_IMAGES=39,32,36,37",
        "SPURS_MERGE_READY_LISTS=0", "SPURS_POOL_SEQUENCE=1",
        "SPURS_POOL_SPIN_US=50",
#endif
        "SPU_INTERP_UNLIFTED=1", "SPURS_JOB_ABI_MIN_IMAGE=32", "SPURS_JOB_CACHE_ENV=1",
        "SPURS_CHAIN_WORKERS=1", "SPURS_JTS_WAKE=1", "SPURS_JTS_DMA_WAKE=1",
        "QUIZTV_GCM_NOTIFY=1", "QUIZTV_PARK_RETRY=1", "QUIZTV_BATCH_TRANSFERS=1",
        "PS3RECOMP_GCM_PPU_PUT_KICK=1", "PS3RECOMP_GCM_SPU_PUT_KICK=1",
#endif
        "PS3_USLEEP_TIMER_TAIL_US=150", "PS3_SHORT_SLEEP_SPIN_US=10", "RSX_CACHE_ENV=1",
        "RSX_PIPELINE_CAPACITY=1024", "RSX_TEXTURE_CAPACITY=256", "RSX_DRAW_CAPACITY=8192",
        "RSX_VERTEX_CAPACITY=1048576", "CULL_FLIP=1", "RSX_TRACK_ZETA=1", "RSX_GUEST_SAMPLERS=1",
        "RSX_PIXEL_WINDOW=1", "RSX_FLIP_BOUNDARY=1", "GCM_STRICT_PARK=1", "GCM_FIFO_STOP_AT_FLIP=1",
        "PS3RECOMP_ENG_PROGRAM_PAIR_ONCE=1", "PS3RECOMP_ENG_VERTEX_BULK=1", "PS3RECOMP_ENG_TEXTURE_ROWS=1",
        "PS3RECOMP_VK_DRAW_BATCH=512", "PS3RECOMP_VK_DRAW_RING=1", "PS3RECOMP_VK_DRAW_PASSES=1",
        "PS3RECOMP_VK_DRAW_CLEARS=1", "PS3RECOMP_VK_DRAW_ASYNC=1", "PS3RECOMP_VK_PRESENT_MODE=mailbox",
        "PS3RECOMP_VK_PRESENT_READBACK=0", "PS3RECOMP_VK_TEXTURE_REUSE=1"
    };
    for (auto entry : settings) {
        if (list) puts(entry);
        else {
            std::string name(entry, static_cast<size_t>(strchr(entry, '=') - entry));
            if (!getenv(name.c_str()) && _putenv(entry)) return 1;
        }
    }
    return 0;
}

// The SDK caches logging and SPURS options in static constructors, and
// register_native reads the SIMD selector there too. main() is too late.
__attribute__((constructor(101))) static void quiz_tv_early_defaults() {
    if (quiz_tv_defaults(false)) abort();
}
