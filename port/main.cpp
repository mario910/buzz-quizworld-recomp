/*
 * ps3recomp game project -- entry point template.
 *
 * This is the runner. It boots a lifted title through the toolkit's PPU
 * scaffold: allocate the flat guest VM, load the PPU ELF named on the command
 * line, register the lifted function table and the HLE NID handlers, start a
 * frame clock, and dispatch the entry OPD.
 *
 * The scaffold does the work; nothing below reimplements it. ppu_load_elf,
 * ppu_recomp_register, ppu_hle_init, ppu_sysprx_register, ppu_fs_register,
 * lv2_init_syscalls and ppu_run all come from the toolkit, compiled into this
 * project from PS3RECOMP_DIR (see CMakeLists.txt). What is left here is the
 * part a port owns: which backend to present through, how the frame clock is
 * paced, and whatever diagnostics the title turns out to need.
 *
 * runtime/ppu/tests/boot_main.cpp in the toolkit is the same boot in its
 * fully-instrumented form -- crash filter, hang watchdog, guest-PC sampling
 * profiler. Read it when a boot goes wrong; copy from it what the title
 * needs. It is deliberately not what a fresh project starts with.
 *
 * The one part that IS duplicated from it is the frame clock below, because a
 * port is expected to change its pacing and a shared one would be the wrong
 * shape for that. It was copied faithfully, comments and all. If a pacing bug
 * is fixed in one of the two, look at the other.
 *
 * This builds on Windows, macOS and Linux. CI builds and runs it against the
 * boot smoke title on the last two, and compile-checks it against clang-cl on
 * the first (tools/check_ppu_scaffold.py).
 */

/* The lifter's generated header, which declares ppu_context and the function
 * table. It comes first: everything below is written against that struct. */
#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdlib>
#include "vblank_clock.h"
#include "buzzer_led.h"
#include <filesystem>
#include <fstream>
#include <thread>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include <atomic>
#include <cmath>
#include <algorithm>
#include <string>
#include <vector>
#if defined(__linux__)
#include <time.h>
#endif
#ifdef __ANDROID__
#include <SDL_system.h>
#include <SDL_messagebox.h>
#include <string>
#include <android/log.h>
#endif
#include <stdexcept>
#include "ppu_recomp.h"
#include "ps3emu/ps3_ftrace.h"
#include "ps3emu/host_controls.h"
#ifdef BUZZ_SPU_AVX512
#include "cpu_isa.h"
#endif
#if defined(BUZZ_SPU_NATIVE_RTZ) && defined(_WIN32)
#include <intrin.h>
#endif

/* The Win32 names -- Sleep, GetTickCount64, CreateThread, InterlockedIncrement,
 * VirtualAlloc, the scalar typedefs -- from one place. On Windows this is a
 * passthrough to <windows.h>; off Windows the toolkit's shim supplies the same
 * names over pthreads and mmap, so the call sites below are written once. */
#include "win32_compat.h"
#include "rsx_idle_wait.h"
#ifdef BUZZ_RENDERER_WAIT_TRACE
#include "renderer_wait_trace.h"
extern "C" uint32_t cellGcm_control_guest_addr(void);
extern "C" uint32_t cellGcm_display_buffer_count(void);
static void trace_fifo_position(int kind) {
    if(!PS3_FT_ON() || !cellGcm_display_buffer_count())return;
    const uint32_t control=cellGcm_control_guest_addr();
    const auto word=[](uint32_t ea) {
        return __builtin_bswap32(__atomic_load_n(reinterpret_cast<const uint32_t*>(vm_base+ea),__ATOMIC_RELAXED));
    };
    const auto now=ps3_ft_now();
    ps3_ft_span(kind,0,word(control),word(control+4),now,now);
}
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
void ps3_sampler_start(void);
extern "C" uint32_t ppu_prof_resolve_host(void*);
extern "C" uint32_t g_last_hle_nid;
extern "C" const char* g_last_hle_name;
static void buzz_crash_module(void* address)
{
    HMODULE module = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                          GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCSTR>(address), &module)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(module, path, sizeof(path));
        fprintf(stderr, " module=%s+0x%llX", path,
                (unsigned long long)((uintptr_t)address - (uintptr_t)module));
    }
}
static LONG WINAPI buzz_crash_report(EXCEPTION_POINTERS* exception)
{
    const auto* record = exception->ExceptionRecord;
    fprintf(stderr, "\n[buzz-crash] code=%08lX host=%p guest-function=%08X\n",
            record->ExceptionCode, record->ExceptionAddress,
            ppu_prof_resolve_host(record->ExceptionAddress));
    fprintf(stderr, "[buzz-crash] last HLE=%08X (%s)\n", g_last_hle_nid,
            g_last_hle_name ? g_last_hle_name : "unknown");
    fprintf(stderr, "[buzz-crash] fault");
    buzz_crash_module(record->ExceptionAddress);
    fprintf(stderr, "\n");
    if (record->NumberParameters >= 2)
        fprintf(stderr, "[buzz-crash] access=%llu address=%llX\n",
                (unsigned long long)record->ExceptionInformation[0],
                (unsigned long long)record->ExceptionInformation[1]);
    void* frames[24];
    const auto count = RtlCaptureStackBackTrace(0, 24, frames, nullptr);
    for (unsigned i = 0; i < count; ++i) {
        fprintf(stderr, "[buzz-crash] #%u host=%p guest-function=%08X",
                i, frames[i], ppu_prof_resolve_host(frames[i]));
        buzz_crash_module(frames[i]);
        fprintf(stderr, "\n");
    }
    fflush(stdout);
    fflush(stderr);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

#ifndef _WIN32
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <sys/mman.h>   /* mmap: the guest arena, see alloc_guest_vm */
#if defined(__linux__) && !defined(__ANDROID__)
#include <sys/prctl.h>
#endif
#endif

#ifdef _WIN32
/* timeBeginPeriod: <windows.h> arrives with WIN32_LEAN_AND_MEAN set, which
 * excludes the multimedia timer API, so it is asked for by name -- and after
 * windows.h, since timeapi.h uses UINT. No shim exists off Windows because
 * there is nothing to shim: the 15.6 ms default timer granularity this works
 * around is a Windows problem. */
#include <timeapi.h>
#include <io.h>
#ifdef BUZZ_REVIVAL
#include <share.h>
#endif
#include "windows_process_qos.h"
#endif

/* ---------------------------------------------------------------------------
 * What the scaffold gives this file
 * -----------------------------------------------------------------------*/
extern "C" {
uint32_t ppu_load_elf(const char* path);      /* ELF -> guest RAM, returns entry OPD */
void     ppu_recomp_register(void);           /* generated: lifted table -> address map */
void     ppu_hle_init(void);                  /* firmware import NID -> HLE handler */
void     ppu_sysprx_register(void);           /* boot-critical CRT (sys_initialize_tls, ...) */
void     buzz_register_question_packs(void);
void     buzz_cleanup_question_packs(void);
void     ppu_fs_register(void);               /* cellFs over the real game directory */
void     lv2_init_syscalls(void);             /* the lv2 syscall table */
int      ppu_run(uint32_t entry_opd, uint32_t stack_top);

/* This project's own: load whatever real system PRX modules the title needs
 * into guest RAM and register their exports. stubs.cpp has the empty version
 * a game with no lifted PRX wants. */
void     ps3_load_prx_modules(void);
void     buzz_register_overrides(void);
#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__))
void     buzz_register_trophy_bridge();
#endif
void     buzz_register_frame_limit(void);
void     buzz_edge_stats(unsigned*, unsigned long long*);
int      buzz_job_corpus_replay(const char* where);
void     buzz_spurs_debug_snapshot(void);
void     buzz_buzzer_stats(void);
int      ppu_prof_snapshot(int, unsigned*, unsigned*, const char**);
void     ppu_report_guest_lrs(void);
const char* ps3_hle_inflight_name(unsigned);

extern const char* ppu_vfs_root;              /* host dir the PS3 mount points map into */

/* The status the guest handed to sys_process_exit. A title that exits that way
 * never returns through ppu_run, so this is only read on the path where the
 * entry function unwound instead. */
extern int     g_sys_process_exit_called;
extern int32_t g_sys_process_exit_code;

/* Host-provided symbols the runtime and the HLE libraries link against. */
uint8_t* vm_base = nullptr;
extern uint32_t ppu_vm_size;                  /* ppu_loader.cpp: the OOB guard */

/* Guest-callback dispatch. g_ps3_guest_caller is the hook the HLE runtime
 * calls back into recompiled code through -- cellSysutil events and the GCM
 * vblank/flip handlers. ppu_guest_call does the OPD -> dispatch. */
typedef void (*ps3_guest_caller_fn)(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t,
                                    uint64_t, uint64_t, uint64_t, uint64_t);
extern ps3_guest_caller_fn g_ps3_guest_caller;
uint64_t ppu_guest_call(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);

/* The GCM half of the frame clock. */
void     cellGcmTickVBlank(void);
void     cellGcmTickFlip(void);
int      cellGcm_take_flip_pending(void);
void     cellGcm_rsx_process_fifo(void);      /* drain get -> put */
void     cellGcm_fifo_kick_wait(unsigned ms); /* interruptible render-worker idle */
void*    cellGcm_fifo_kick_event(void);
unsigned cellGcm_flip_request_count(void);
}

/* ---------------------------------------------------------------------------
 * RSX present backend
 * -----------------------------------------------------------------------*/
/* D3D12 on Windows, Metal on Apple, and the null backend's headless software
 * path anywhere else -- the same selection runtime/host/host_posix.c and the
 * toolkit's boot harness make. All three expose the same three entry points,
 * so the frame clock below is backend-agnostic. */
#if defined(_WIN32) && !defined(BUZZ_EXPERIMENTAL_VULKAN)
extern "C" int  rsx_d3d12_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_d3d12_backend_present(void);
extern "C" uint64_t rsx_d3d12_backend_presented_frames(void);
extern "C" int  rsx_d3d12_backend_pump_messages(void);
#  define rsx_backend_init    rsx_d3d12_backend_init
#  define rsx_backend_present rsx_d3d12_backend_present
#  define rsx_backend_present_serial rsx_d3d12_backend_presented_frames
#  define rsx_backend_pump    rsx_d3d12_backend_pump_messages
#  define RSX_BACKEND_NAME    "D3D12"
#elif defined(PS3RECOMP_RSX_VULKAN)
extern "C" int  rsx_vulkan_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_vulkan_backend_present(void);
extern "C" uint64_t rsx_vulkan_backend_presented_frames(void);
extern "C" int  rsx_vulkan_backend_pump_messages(void);
extern "C" int  rsx_vulkan_backend_windowed(void);
extern "C" void rsx_vulkan_backend_redisplay(void);
#  define rsx_backend_init    rsx_vulkan_backend_init
#  define rsx_backend_redisplay rsx_vulkan_backend_redisplay
#  define rsx_backend_present rsx_vulkan_backend_present
#  define rsx_backend_present_serial rsx_vulkan_backend_presented_frames
#  define rsx_backend_pump    rsx_vulkan_backend_pump_messages
#  define RSX_BACKEND_NAME    "Vulkan"
#elif defined(__APPLE__)
extern "C" int  rsx_metal_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_metal_backend_present(void);
extern "C" int  rsx_metal_backend_pump_messages(void);
void buzz_macos_input_start();
void buzz_macos_input_frame();
#  define rsx_backend_init    rsx_metal_backend_init
#  define rsx_backend_present rsx_metal_backend_present
#  define rsx_backend_pump    rsx_metal_backend_pump_messages
#  define RSX_BACKEND_NAME    "Metal"
#else
extern "C" int  rsx_null_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_null_backend_present(void);
extern "C" int  rsx_null_backend_pump_messages(void);
#  define rsx_backend_init    rsx_null_backend_init
#  define rsx_backend_present rsx_null_backend_present
#  define rsx_backend_pump    rsx_null_backend_pump_messages
#  define RSX_BACKEND_NAME    "null (headless software)"
#endif

/* ---------------------------------------------------------------------------
 * Configuration
 * -----------------------------------------------------------------------*/
/* The flat VM must span every region the PS3 memory map uses, not just the
 * game image: sys_ppu_thread_create puts thread stacks at 0xD0000000, so a
 * smaller arena makes every spawned thread's stack access out of bounds. */
#define VM_SIZE       0x100010000ull   /* the full 32-bit guest space + a 64K guard */
#define STACK_TOP     0x0FF00000u      /* main-thread stack, below the 0x10000000 segment */
#define WINDOW_WIDTH  1280
#define WINDOW_HEIGHT 720

/* ---------------------------------------------------------------------------
 * Frame clock
 * -----------------------------------------------------------------------*/
/* On real hardware the RSX raises a vblank interrupt about 60 times a second
 * and that is what drives the game's frame loop. With no RSX it is synthesized
 * here: a host thread calls cellGcmTickVBlank/TickFlip, which invoke the
 * handlers the guest registered, and drains the GCM FIFO. Without this the
 * title initialises, registers its handlers and then waits forever.
 *
 * The ticks are driven off real elapsed time rather than off how long present()
 * took. A hidden or occluded window makes present block hard, and pacing the
 * ticks behind it paces the whole game behind it. */
static volatile LONG g_frames_presented = 0;

/* Frames handed to the backend at a guest FLIP boundary -- one per frame the
 * guest actually finished. The presents made before the guest's first flip, so
 * a fresh window is not left blank through a long boot, carry no guest frame
 * and are deliberately not counted. */
extern "C" unsigned ppu_boot_frames_presented(void)
{
#ifdef __ANDROID__
    // The startup sampler reads this concurrently with InterlockedIncrement.
    return (unsigned)__atomic_load_n(&g_frames_presented, __ATOMIC_RELAXED);
#else
    return (unsigned)g_frames_presented;
#endif
}

/* Opt-in matched-backend measurements. Buffered CSV, no captures or file polling;
 * all counters belong to this RSX/window thread. Never enabled in normal play. */
static FILE* g_render_perf_file;
static uint64_t g_render_perf_epoch,g_render_perf_previous,g_render_perf_flush;
static uint64_t g_render_perf_drain_ns;
#if defined(__linux__)
static int64_t g_render_perf_drain_cpu_ns;
static int64_t render_thread_cpu_ns()
{
    timespec t;
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t) != 0) return -1;
    return int64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
}
#endif
static uint64_t g_render_perf_present_ns,g_render_perf_serial;
static unsigned g_render_perf_drains,g_render_perf_calls;
static uint64_t g_render_perf_idle_ns,g_render_perf_idle_budget_ns,g_render_perf_max_idle_ns,g_render_perf_tick_late_ns;
static unsigned g_render_perf_waits,g_render_perf_ticks;
static bool g_rsx_early_flip;
#ifdef BUZZ_RSX_READY_CHECK
extern "C" int buzz_gcm_fifo_ready(void);
#endif
static void render_perf_init(void)
{
#ifdef _WIN32
    const wchar_t* path=_wgetenv(L"BUZZ_RENDER_PERF");
    if(path&&*path)g_render_perf_file=_wfopen(path,L"wb");
#else
    const char* path=getenv("BUZZ_RENDER_PERF");
    if(path&&*path)g_render_perf_file=fopen(path,"wb");
#endif
    if(!path||!*path)return;
    if(!g_render_perf_file){fprintf(stderr,"[render-perf] cannot open diagnostic CSV\n");return;}
    setvbuf(g_render_perf_file,nullptr,_IOFBF,16384);
    g_render_perf_epoch=g_render_perf_flush=ps3_ft_now();
    fputs("frame,presented_delta,elapsed_ms,interval_ms,drain_ms,present_ms,drain_calls,guest_present_calls,backend,idle_ms,idle_budget_ms,max_idle_ms,tick_late_ms,waits,ticks", g_render_perf_file);
#if defined(__linux__)
    fputs(",drain_cpu_ms", g_render_perf_file);
#endif
    fputc('\n', g_render_perf_file);
    fprintf(stderr,"[render-perf] buffered frame timing enabled (%s); disable image captures for comparisons\n",RSX_BACKEND_NAME);
}
static uint64_t g_frame_drain_ns;   /* FIFO drain time since the last present */
static void drain_guest_fifo(void)
{
#if defined(__linux__)
    const int64_t cpu_start = g_render_perf_file ? render_thread_cpu_ns() : -1;
#endif
    const uint64_t start=ps3_ft_now();cellGcm_rsx_process_fifo();
    const uint64_t spent=ps3_ft_now()-start;
    g_frame_drain_ns+=spent;
    if(g_render_perf_file){
        g_render_perf_drain_ns+=spent;
        ++g_render_perf_drains;
#if defined(__linux__)
        const int64_t cpu_end = render_thread_cpu_ns();
        if (cpu_start < 0 || cpu_end < cpu_start) g_render_perf_drain_cpu_ns = -1;
        else if (g_render_perf_drain_cpu_ns >= 0) g_render_perf_drain_cpu_ns += cpu_end - cpu_start;
#endif
    }
}
/* With the 30 FPS cap the guest thread is paced (port/frame_limit.cpp), but
 * the SPU/RSX work after it varies, so presents landed 30-38 ms apart: on a
 * 60 Hz display some frames stayed one refresh, others three. Present on a
 * 33.3 ms grid instead: an early frame waits for its slot (at most
 * BUZZ_PRESENT_HOLD_MS, disabled by default), a late one presents at once
 * and moves the grid later by half its lateness, and the grid creeps back
 * earlier by 1/64 of each hold so the added latency stays small. (Moving it
 * by the whole lateness let the delay reach the guest's flip wait: 29.6 FPS.)
 * A whole missed period resynchronizes. The FIFO drain resumes right after. */
static void present_hold(void)
{
    static long long hold_max_ns=-1;
    if(hold_max_ns<0){
        const char* e=getenv("BUZZ_PRESENT_HOLD_MS");
        const long ms=e&&*e?strtol(e,nullptr,10):0;
        hold_max_ns=ms>0&&ms<=16?ms*1000000ll:0;
    }
    static uint64_t grid=0;
    const uint64_t drained=g_frame_drain_ns;g_frame_drain_ns=0;
    if(!hold_max_ns||ps3_host_get_frame_limit()!=30){grid=0;return;}
    constexpr uint64_t period=1000000000ull/30,margin=5000000ull;
    uint64_t now=ps3_ft_now();
    if(!grid||now>=grid+period){grid=now+period;return;}
    if(now>=grid){grid+=(now-grid)/2+period;return;}
    /* The next frame's RSX work starts only after this hold. Take the frame
     * just drained as its estimate and keep 5 ms spare, so a heavy scene is
     * never pushed past its slot by the wait. */
    uint64_t budget=(uint64_t)hold_max_ns;
    budget=drained+margin>=period?0:(period-drained-margin<budget?period-drained-margin:budget);
    uint64_t hold=grid-now;
    if(hold>budget){grid-=hold-budget;hold=budget;}
    if(!hold){grid+=period;return;}
    grid-=hold/64;
    const uint64_t due=now+hold;
#ifdef _WIN32
    static HANDLE timer=CreateWaitableTimerExW(nullptr,nullptr,0x00000002,TIMER_ALL_ACCESS);
    if(timer&&hold>300000){
        LARGE_INTEGER t;t.QuadPart=-(long long)((hold-200000)/100);
        if(SetWaitableTimer(timer,&t,0,nullptr,nullptr,FALSE))WaitForSingleObject(timer,INFINITE);
    }
#else
    if(hold>300000)std::this_thread::sleep_for(std::chrono::nanoseconds(hold-200000));
#endif
    while(ps3_ft_now()<due)YieldProcessor();
    grid+=period;
}

static void present_guest_frame(void)
{
#ifdef BUZZ_RENDERER_WAIT_TRACE
    const uint64_t trace_present_start=buzz_wait_trace_begin();
#endif
    present_hold();
    const uint64_t start=g_render_perf_file?ps3_ft_now():0;
    rsx_backend_present();
#ifdef BUZZ_RENDERER_WAIT_TRACE
    buzz_wait_trace_end(BUZZ_FT_HOST_PRESENT,0,0,trace_present_start);
#endif
    /* Mailbox/unsynchronised presentation already submitted this flip. With
     * Vulkan or host pacing enabled, deliver its completion now instead of adding a
     * second wait for the next synthetic vblank. TickFlip only completes an
     * executed FIFO flip; it does not manufacture a completion or skip fences. */
    const unsigned frame_limit=ps3_host_get_frame_limit();
    if (g_rsx_early_flip || frame_limit==30 || frame_limit==60) cellGcmTickFlip();
    /* This thread increments and guest threads read, so interlocked rather
     * than a volatile ++, which on arm64 is neither atomic nor a fence. */
    [[maybe_unused]] const auto frame=InterlockedIncrement(&g_frames_presented);
    if(g_render_perf_file){
        const uint64_t now=ps3_ft_now();
        g_render_perf_present_ns+=now-start;++g_render_perf_calls;
#ifdef rsx_backend_present_serial
        const auto serial=rsx_backend_present_serial();
#else
        const auto serial=(uint64_t)frame; // legacy non-benchmark backends
#endif
        if(serial==g_render_perf_serial)return;
        fprintf(g_render_perf_file,"%llu,%llu,%.3f,%.3f,%.3f,%.3f,%u,%u,%s,%.3f,%.3f,%.3f,%.3f,%u,%u",
            (unsigned long long)serial,(unsigned long long)(serial-g_render_perf_serial),
            double(now-g_render_perf_epoch)/1e6,g_render_perf_previous?double(now-g_render_perf_previous)/1e6:0.0,
            double(g_render_perf_drain_ns)/1e6,double(g_render_perf_present_ns)/1e6,g_render_perf_drains,g_render_perf_calls,RSX_BACKEND_NAME,
            double(g_render_perf_idle_ns)/1e6,double(g_render_perf_idle_budget_ns)/1e6,
            double(g_render_perf_max_idle_ns)/1e6,double(g_render_perf_tick_late_ns)/1e6,g_render_perf_waits,g_render_perf_ticks);
#if defined(__linux__)
        fputc(',', g_render_perf_file);
        if (g_render_perf_drain_cpu_ns >= 0)
            fprintf(g_render_perf_file, "%.3f", double(g_render_perf_drain_cpu_ns) / 1e6);
        g_render_perf_drain_cpu_ns = 0;
#endif
        fputc('\n', g_render_perf_file);
        g_render_perf_serial=serial;g_render_perf_previous=now;g_render_perf_drain_ns=0;
        g_render_perf_present_ns=0;g_render_perf_drains=0;g_render_perf_calls=0;
        g_render_perf_idle_ns=g_render_perf_idle_budget_ns=g_render_perf_max_idle_ns=g_render_perf_tick_late_ns=0;
        g_render_perf_waits=g_render_perf_ticks=0;
        if(now-g_render_perf_flush>=500000000ull){
            if(fflush(g_render_perf_file)||ferror(g_render_perf_file)){
                fprintf(stderr,"[render-perf] CSV write failed; measurements disabled\n");
                fclose(g_render_perf_file);g_render_perf_file=nullptr;
            }
            g_render_perf_flush=now;
        }
    }
}

#ifdef _WIN32
static BOOL CALLBACK finish_game_window_startup(HWND window, LPARAM icon)
{
    if (icon) {
        SendMessageW(window, WM_SETICON, ICON_BIG, icon);
        SendMessageW(window, WM_SETICON, ICON_SMALL, icon);
    }
    const char* background = getenv("RSX_WINDOW_BACKGROUND");
    if (IsIconic(window) && (!background || strcmp(background, "1") != 0))
        ShowWindow(window, SW_RESTORE);
    return TRUE;
}
#endif

#if defined(BUZZ_PGO_GENERATE)
extern "C" int __llvm_profile_write_file(void);
#endif

[[noreturn]] static void exit_host_process(int status)
{
#ifndef __ANDROID__
    // Linux and macOS skip atexit below. Finish writes before teardown.
    for (auto& lights : buzz_hid::lights) lights.detach();
#endif
#if defined(__APPLE__) || (defined(__linux__) && !defined(__ANDROID__))
    // Guest/SPURS and virtual USB workers still use global storage. Static
    // teardown can destroy the buzzer mutex while its worker is polling it.
    // Preserve buffered logs and frame timings before ending all threads.
    fflush(nullptr);
#if defined(BUZZ_PGO_GENERATE)
    // _Exit bypasses the profile runtime atexit handler. Workers remain live;
    // their instrumentation counters use atomic updates in training builds.
    if (__llvm_profile_write_file() != 0)
        fprintf(stderr, "[pgo] Failed to write training profile.\n");
#endif
    buzz_cleanup_question_packs();
    std::_Exit(status);
#else
    exit(status);
#endif
}

static void exit_closed_window()
{
    fprintf(stderr, "[host] Game window closed; exiting experimental process.\n");
    exit_host_process(0);
}

static DWORD WINAPI frame_clock(LPVOID)
{
    SetThreadDescription(GetCurrentThread(), L"RSX worker (FIFO + renderer)");
    const char* title = getenv("PS3_TITLE");
    if (!title || !*title) title = "Buzz! Quiz World";
#ifdef BUZZ_EXPERIMENTAL_VULKAN
#ifdef _WIN32
    if(!getenv("PS3RECOMP_VK_WINDOW"))_putenv_s("PS3RECOMP_VK_WINDOW","1");
    if(!getenv("PS3RECOMP_VK_GUEST_PROGRAMS"))_putenv_s("PS3RECOMP_VK_GUEST_PROGRAMS","1");
#else
    setenv("PS3RECOMP_VK_WINDOW","1",0);
    setenv("PS3RECOMP_VK_GUEST_PROGRAMS","1",0);
#endif
#endif

#ifdef __ANDROID__
    // Frame timing alone is cheap. The Vulkan breakdown reads the clock around
    // every draw (~5% of the render thread), so it needs its own marker.
    if (std::filesystem::exists("profile-frames"))
        setenv("BUZZ_RENDER_PERF", "frame-times.csv", 0);
    if (std::filesystem::exists("profile-vulkan"))
        setenv("PS3RECOMP_VK_PROFILE", "1", 0);
#endif
    int rsx_ok = (rsx_backend_init(WINDOW_WIDTH, WINDOW_HEIGHT, title) == 0);
#ifdef __APPLE__
    if (!rsx_ok) return 1;
    buzz_macos_input_start();
#endif
#ifdef _WIN32
    if (rsx_ok) {
        const auto icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
        EnumThreadWindows(GetCurrentThreadId(), finish_game_window_startup, reinterpret_cast<LPARAM>(icon));
    }
#endif
    fprintf(stderr, "[rsx] %s backend init %s\n", RSX_BACKEND_NAME,
            rsx_ok ? "OK -- window open" : "FAILED");
#if defined(__linux__) && defined(BUZZ_STANDALONE)
    const char* window = getenv("PS3RECOMP_VK_WINDOW");
    if (!rsx_ok || ((!window || strcmp(window, "0")) && !rsx_vulkan_backend_windowed())) {
        fprintf(stderr, "Cannot open a Vulkan window. Check the display session and Vulkan driver.\n");
        exit(EXIT_FAILURE);
    }
#endif
    render_perf_init();

    unsigned  last_flip = 0;
    buzz::VblankClock vblank(ps3_ft_now());
    ULONGLONG last_report = GetTickCount64();
    const char* trace_trigger=getenv("BUZZ_TRACE_TRIGGER");
    ULONGLONG next_trace_check=0;
    unsigned idle_ms = 4;
    if (const char* e = getenv("BUZZ_GCM_IDLE_MS")) {
        char* end = nullptr;
        unsigned long value = strtoul(e, &end, 10);
        if (end != e && !*end && value <= 16) idle_ms = (unsigned)value;
    }
    fprintf(stderr, "[rsx] worker idle timeout=%u ms (FIFO kick enabled)\n", idle_ms);

    const auto enabled=[](const char* key,bool fallback) { const char* value=getenv(key);return value && *value ? !strcmp(value,"1") : fallback; };
#ifdef BUZZ_RSX_READY_CHECK
    const bool ready_check=enabled("BUZZ_RSX_READY_CHECK",true);
    fprintf(stderr,"[rsx] consumer readiness check=%d\n",ready_check);
#endif
#ifdef BUZZ_EXPERIMENTAL_VULKAN
    g_rsx_early_flip=enabled("BUZZ_RSX_EARLY_FLIP",true);
#else
    g_rsx_early_flip=enabled("BUZZ_RSX_EARLY_FLIP",false);
#endif
#ifdef _WIN32
    const bool precise_wait=enabled("BUZZ_RSX_PRECISE_WAIT",true);
    const bool poll_before_arm=enabled("BUZZ_RSX_POLL_BEFORE_ARM",true);
    buzz::RsxIdleWait idle_timer;
    const char* kick_option=getenv("GCM_FIFO_KICK");
    const bool fifo_kick_enabled=!(kick_option && *kick_option=='0');
    fprintf(stderr,"[rsx] pacing precise=%d early-flip=%d poll-before-arm=%d\n",precise_wait,g_rsx_early_flip,poll_before_arm);
#else
    fprintf(stderr,"[rsx] pacing native-wait early-flip=%d\n",g_rsx_early_flip);
#endif

    for (;;) {
        // Still interruptible by guest fences, but never sleep a full idle
        // interval when the next vblank is less than that interval away.
        const uint64_t idle_start=ps3_ft_now();
        unsigned idle_budget=vblank.wait_ms(idle_start, idle_ms);
#ifdef BUZZ_RSX_READY_CHECK
        // Keep the normal pause/30-FPS pacing. Otherwise, a successful prior
        // drain plus fresh PUT can prove that sleeping would delay ready work.
        if(idle_budget && ready_check && !ps3_host_get_paused() &&
           ps3_host_get_frame_limit()!=30 && buzz_gcm_fifo_ready())idle_budget=0;
#endif
        const uint64_t idle_budget_ns=idle_budget*1000000ull;
        bool waited=false;
#ifdef BUZZ_RENDERER_WAIT_TRACE
        unsigned trace_wait_reason=0;
        trace_fifo_position(BUZZ_FT_FIFO_BEFORE_IDLE);
#endif
#ifdef _WIN32
        // The 30 FPS path has its own guest/present pacing. Preserve its SDK
        // wait; shorter idle wakeups improve tails but can reduce throughput
        // when combined with that separate pacing schedule.
        if(precise_wait && ps3_host_get_frame_limit()!=30){
            HANDLE kick=fifo_kick_enabled ? (HANDLE)cellGcm_fifo_kick_event() : nullptr;
            const auto wait_result=idle_timer.wait(kick,idle_budget_ns,poll_before_arm);
            waited=wait_result!=buzz::RsxIdleWait::Result::fallback;
#ifdef BUZZ_RENDERER_WAIT_TRACE
            trace_wait_reason=wait_result==buzz::RsxIdleWait::Result::kick?1:waited?2:0;
#endif
        }
#endif
        if(!waited)cellGcm_fifo_kick_wait(idle_budget);
#ifdef BUZZ_RENDERER_WAIT_TRACE
        buzz_wait_trace_end(BUZZ_FT_RSX_IDLE,trace_wait_reason,idle_budget,idle_start);
        trace_fifo_position(BUZZ_FT_FIFO_AFTER_IDLE);
#endif
        if(g_render_perf_file){
            const uint64_t spent=ps3_ft_now()-idle_start;
            g_render_perf_idle_ns+=spent;g_render_perf_idle_budget_ns+=idle_budget_ns;
            if(spent>g_render_perf_max_idle_ns)g_render_perf_max_idle_ns=spent;
            ++g_render_perf_waits;
        }
#ifdef rsx_backend_redisplay
        /* Host pause (PC menu): no vblank, flip or FIFO drain reaches the
         * guest, so its frame loop waits; the window keeps showing the last
         * frame under the menu. Ticks are not caught up afterwards. */
        if (rsx_ok && ps3_host_get_paused()) {
            if (rsx_backend_pump() != 0) {
                exit_closed_window();
            }
            rsx_backend_redisplay();
            Sleep(16);
            vblank.reset(ps3_ft_now());
            continue;
        }
#endif
        ULONGLONG now = GetTickCount64();
        if(trace_trigger && now>=next_trace_check &&
           __atomic_load_n(&g_ps3_ft.on,__ATOMIC_ACQUIRE)==4){
            next_trace_check=now+250;
            FILE* trigger=fopen(trace_trigger,"rb");
            if(trigger){fclose(trigger);
                if(ps3_ft_activate_pending())fprintf(stderr,"[ftrace] first capture activation requested by marker\n");}
        }
        if (now - last_report >= 5000) {
            unsigned jobs = 0;
            unsigned long long bytes = 0;
            buzz_edge_stats(&jobs, &bytes);
            buzz_buzzer_stats();
            static bool captured = false;
            if (!captured) { captured = true; buzz_spurs_debug_snapshot(); }
            static unsigned reported_flip=~0u,stalled_reports=0;
            const unsigned flip=cellGcm_flip_request_count();
            stalled_reports=flip==reported_flip?stalled_reports+1:0;
            reported_flip=flip;
            if(getenv("BUZZ_BOOT_TRACE") && stalled_reports==2){
                buzz_spurs_debug_snapshot();
                ppu_report_guest_lrs();
                for(unsigned t=0;t<64;++t)if(const char* name=ps3_hle_inflight_name(t))
                    fprintf(stderr,"[boot-hle] tid=%u in=%s\n",t,name);
                for(int slot=0;slot<64;++slot){
                    unsigned tid=0,pc=0;const char* name=nullptr;
                    if(ppu_prof_snapshot(slot,&tid,&pc,&name))
                        fprintf(stderr,"[boot-thread] tid=%u pc=%08X name=%s\n",tid,pc,name?name:"");
                }
            }
            fprintf(stderr, "[buzz-progress] decompressed-jobs=%u bytes=%llu flips=%u presented=%u\n",
                    jobs, bytes, cellGcm_flip_request_count(), ppu_boot_frames_presented());
            /* Redirected UCRT streams otherwise issue thousands of tiny pipe
             * writes per second. Keep logs bounded-latency without paying
             * that cost for every diagnostic character. */
            fflush(stdout);
            fflush(stderr);
            last_report = now;
        }

        int fired = 0;
        const uint64_t tick_now = ps3_ft_now();
        while (vblank.due(tick_now) && fired < 240) {
            if(g_render_perf_file){
                const uint64_t late=tick_now-vblank.deadline();
                if(late>g_render_perf_tick_late_ns)g_render_perf_tick_late_ns=late;
                ++g_render_perf_ticks;
            }
            cellGcmTickVBlank();
            cellGcmTickFlip();
            /* Present a pending flip BEFORE draining any further. The flip
             * fires at a get==put frame boundary on the guest thread, so the
             * batch held right now is exactly the completed frame; presenting
             * after the drain races the guest's next-frame writes and shows a
             * mixed one. */
            if (rsx_ok && cellGcm_take_flip_pending()) {
                present_guest_frame();
                last_flip = cellGcm_flip_request_count();
            }
            /* Drain the FIFO every tick. This is what writes the RSX sync-fence
             * labels the game's per-frame logic blocks on, so it has to keep
             * advancing at 60 Hz even while present() throttles. */
            if (rsx_ok) drain_guest_fifo();
            vblank.advance();             /* exact 60 Hz, no millisecond drift */
            fired++;
        }
        if (fired >= 240) vblank.reset(ps3_ft_now());   /* fell too far behind -- resync */

        /* Drain at the outer cadence too, not only on the 16 ms tick: titles
         * fence every render pass on a label the drain writes, and one wave of
         * those at 16 ms apiece paces the guest into single-figure frame rates.
         * The real RSX writes them in microseconds. */
        if (rsx_ok) {
            if (cellGcm_take_flip_pending()) {
                present_guest_frame();
                last_flip = cellGcm_flip_request_count();
            }
            drain_guest_fifo();

            if (rsx_backend_pump() != 0) {
                /* The guest entry runs on another thread and does not return
                 * when its host window disappears. Merely disabling RSX left
                 * the entire PPU/SPURS workload alive invisibly. Match the
                 * runner's existing sys_process_exit lifetime: closing this
                 * experimental host window ends this process as well. */
                exit_closed_window();
            }
#ifdef __APPLE__
            buzz_macos_input_frame();
#endif
            /* Present on a guest flip. A present on a fixed clock can catch the
             * drain mid-frame and flash a partial one. Before the first flip
             * present freely, so the window is not blank during boot. */
            unsigned fc = cellGcm_flip_request_count();
            if (fc != last_flip) {
                /* The drain just reached a flip. Claim its pending flag here
                 * too, or the next iteration presents this frame a second
                 * time before draining any new commands. */
                cellGcm_take_flip_pending();
                present_guest_frame();
                last_flip = fc;
            } else if (fc == 0) {
                rsx_backend_present();
            }
        }
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Ultrawide (Hor+) camera: the aspect_ratio preference (21:9, 32:9)
 * -----------------------------------------------------------------------*/
/* The 3D cameras receive a fixed 16:9 aspect from two TOC float constants,
 * read by `lfs f1,d(r2)` before the Edge camera SetAspect calls. The lifted
 * code reads them from guest memory, so rewriting the constants widens the
 * view; the frame is still 1280x720 and the presenter shows it at the chosen
 * aspect (letterboxed in a window of another shape), only once both constants
 * are patched. The loads are found by their surrounding code (branch targets
 * and TOC displacements masked), which is the same in EU 1.00, US 1.00 and
 * 1.02. */

/* Ultrawide: before and between questions the game parks the answer bars
 * just past the 16:9 edge, which a wider view shows. Their slide clips live in
 * GLOBAL.PAK Global/GRAPHICS/BZ3_GUI/InGame.ean (stored, EA03, raw BE float3
 * translation keys). Stretch every translation key away from the resting
 * point so the parked end is past the real screen edge; clip length, and
 * so the arrival time, are unchanged. Applied as 4-byte patches on reads,
 * each only if the original bytes match. */
struct ReadWordPatch {uint64_t offset;uint32_t from,to;};
static std::vector<ReadWordPatch> s_read_patches;
static uint64_t s_read_patch_lo=~0ull,s_read_patch_hi=0;
static std::atomic<unsigned> s_read_patch_applied{0};

static void apply_read_patches(uint64_t offset,uint8_t* data,size_t bytes)
{
    if(offset>=s_read_patch_hi||offset+bytes<=s_read_patch_lo)return;
    unsigned applied=0;
    for(const auto& p:s_read_patches) {
        if(p.offset<offset||p.offset+4>offset+bytes)continue;
        uint8_t* q=data+(p.offset-offset);uint32_t word;memcpy(&word,q,4);
        if(word==p.from){memcpy(q,&p.to,4);++applied;}
    }
    if(applied) {
        const unsigned total=s_read_patch_applied.fetch_add(applied)+applied;
        fprintf(stderr,"[aspect] answer bar slides stretched: %u words at file offset 0x%llX guest 0x%08X (total %u)\n",
                applied,(unsigned long long)offset,(unsigned)(data-vm_base),total);
    }
}

static void build_answer_bar_patches(const char* root,float aspect)
{
    // 1 at 16:9; tuned in game so the parked bars clear the edge at 21:9 and 32:9.
    const float stretch=(std::max)(1.0f,1.0f+(aspect-16.0f/9.0f)*1.4f);
    const std::string pak=std::string(root)+"/PS3_GAME/USRDIR/GAME/GLOBAL.PAK";
    FILE* f=fopen(pak.c_str(),"rb");
    if(!f){fprintf(stderr,"[aspect] %s not found; answer bars not patched\n",pak.c_str());return;}
    auto read_at=[&](uint64_t at,size_t n){std::vector<uint8_t> v(n);
        if(fseek(f,(long)at,SEEK_SET)||fread(v.data(),1,n,f)!=n)v.clear();return v;};
    auto le16=[](const uint8_t* p){return unsigned(p[0])|unsigned(p[1])<<8;};
    auto le32=[](const uint8_t* p){return uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;};
    fseek(f,0,SEEK_END);const long size=ftell(f);
    const size_t tail_bytes=size<0x10100?(size_t)size:0x10100;
    const auto tail=read_at((uint64_t)size-tail_bytes,tail_bytes);
    uint64_t data_at=0;size_t data_bytes=0;
    for(size_t i=tail.size()>=22?tail.size()-22:0;i!=size_t(-1)&&!tail.empty();--i) {
        if(le32(&tail[i])!=0x06054B50u)continue;
        const auto dir=read_at(le32(&tail[i+16]),le32(&tail[i+12]));
        const char* want="Global/GRAPHICS/BZ3_GUI/InGame.ean";
        for(size_t p=0;p+46<=dir.size()&&le32(&dir[p])==0x02014B50u;) {
            const unsigned name=le16(&dir[p+28]),extra=le16(&dir[p+30]),comment=le16(&dir[p+32]);
            if(p+46+name<=dir.size()&&name==strlen(want)&&!memcmp(&dir[p+46],want,name)&&!le16(&dir[p+10])) {
                const auto local=read_at(le32(&dir[p+42]),30);
                if(local.size()==30&&le32(local.data())==0x04034B50u) {
                    data_at=le32(&dir[p+42])+30+le16(&local[26])+le16(&local[28]);
                    data_bytes=le32(&dir[p+24]);
                }
                break;
            }
            p+=46+name+extra+comment;
        }
        break;
    }
    const auto d=data_bytes?read_at(data_at,data_bytes):std::vector<uint8_t>();
    fclose(f);
    if(d.empty()){fprintf(stderr,"[aspect] InGame.ean not found in GLOBAL.PAK; answer bars not patched\n");return;}
    auto be16=[&](size_t p){return unsigned(d[p])<<8|d[p+1];};
    auto be32=[&](size_t p){return uint32_t(d[p])<<24|uint32_t(d[p+1])<<16|uint32_t(d[p+2])<<8|d[p+3];};
    auto f32=[&](size_t p){const uint32_t w=be32(p);float v;memcpy(&v,&w,4);return v;};
    unsigned clips=0;
    struct Slide {float rest[3],parked[3];};
    std::vector<Slide> slides;
    // Move one BE float3 key away from a resting point by the stretch.
    auto stretch_key=[&](size_t p,const float* rest) {
        for(unsigned q=0;q<3;++q) {
            const float v=f32(p+q*4),nv=rest[q]+(v-rest[q])*stretch;
            uint32_t bits;memcpy(&bits,&nv,4);
            if(bits==be32(p+q*4))continue;
            ReadWordPatch patch{data_at+p+q*4,0,__builtin_bswap32(bits)};
            memcpy(&patch.from,&d[p+q*4],4);
            s_read_patches.push_back(patch);
            s_read_patch_lo=(std::min)(s_read_patch_lo,patch.offset);
            s_read_patch_hi=(std::max)(s_read_patch_hi,patch.offset+4);
        }
    };
    auto close_to=[&](size_t p,const float* v){
        for(unsigned q=0;q<3;++q)if(std::fabs(f32(p+q*4)-v[q])>0.01f)return false;return true;};
    for(size_t c=0;c+96<=d.size();c+=16) {
        if(be32(c)!=0x45413033u)continue;
        // One joint, one key block, only an animated translation among T/S, no static T.
        if(be16(c+14)!=1||be16(c+18)!=2||be16(c+38)||be16(c+24)||be16(c+32)!=1)continue;
        unsigned animated[4],total=0;
        for(unsigned k=0;k<4;++k){animated[k]=be16(c+30+k*2);total+=animated[k];}
        const size_t dt=c+52+be32(c+52),tt=c+56+be32(c+56);
        if(dt+8>d.size()||tt+4>d.size())continue;
        const size_t blk=c+be32(dt+4);const unsigned width=be16(tt+2);
        if(blk+16>d.size())continue;
        size_t cur=blk+16,first[4],interior[4],last[4],interior_bytes[4];
        for(unsigned k=0;k<4;++k){first[k]=cur;cur+=be16(blk+k*2);}
        cur+=(size_t(total)*width+7)/8;
        for(unsigned k=0;k<4;++k){if(k==3)cur=(cur+3)&~size_t(3);interior[k]=cur;interior_bytes[k]=be16(blk+8+k*2);cur+=interior_bytes[k];}
        cur=blk+((cur-blk+15)&~size_t(15));
        if(cur+16>d.size())continue;
        const size_t end=cur;cur+=16;
        for(unsigned k=0;k<4;++k){last[k]=cur;cur+=be16(end+k*2);}
        if(cur>d.size()||interior_bytes[1]%12)continue;
        // Bars rest at (5.374,0,0) and park ~20 units to the right; the bar
        // group rests at the origin and parks ~30 units to the upper left.
        static const float rests[2][3]={{5.374f,0,0},{0,0,0}};
        const float* rest_pose=nullptr;size_t rest=0,parked=0;
        for(const auto& r:rests) {
            if(close_to(first[1],r)){rest_pose=r;rest=first[1];parked=last[1];break;}
            if(close_to(last[1],r)){rest_pose=r;rest=last[1];parked=first[1];break;}
        }
        if(!rest_pose||std::fabs(f32(parked)-f32(rest))<10.0f||std::fabs(f32(parked+8))>0.01f)continue;
        Slide slide;
        for(unsigned q=0;q<3;++q){slide.rest[q]=rest_pose[q];slide.parked[q]=f32(parked+q*4);}
        slides.push_back(slide);
        std::vector<size_t> keys={first[1],last[1]};
        for(size_t p=interior[1];p<interior[1]+interior_bytes[1];p+=12)keys.push_back(p);
        for(size_t p:keys)stretch_key(p,rest_pose);
        ++clips;
    }
    // Before the first slide the bars wait in their skeleton's default pose
    // (ES01, 48 bytes Q/T/S per joint), which is a clip's parked end.
    unsigned defaults=0;
    for(size_t c=0;c+24<=d.size();c+=16) {
        if(be32(c)!=0x45533031u||be16(c+12)!=1)continue;
        const size_t t=c+20+be32(c+20)+16;
        if(t+12>d.size())continue;
        for(const auto& s:slides)if(close_to(t,s.parked)){stretch_key(t,s.rest);++defaults;break;}
    }
    printf("[aspect] answer bar slide clips: %u, parked defaults: %u, stretch %.2f, %zu key words\n",
           clips,defaults,stretch,s_read_patches.size());
    if(!s_read_patches.empty())ps3_host_set_read_patch(apply_read_patches);
}

// Keep branch opcodes and the displacement of TOC-relative loads out of the match.
static uint32_t aspect_site_mask(uint32_t w)
{
    const uint32_t op=w>>26,ra=(w>>16)&31;
    if(op==18)return w&0xFC000003u;
    if(op==16)return w&0xFFFF0003u;
    if(ra==2&&((op>=32&&op<=55)||op==14))return w&0xFFFF0000u;
    if(ra==2&&op==58)return w&0xFFFF0003u;
    return w;
}

/* Full-screen movies (the intro FMV): Video.SetScreensToFmv builds the movie
 * quad as 640 x the UI canvas constant, so a widened canvas stretched the film
 * to the whole screen. While the game builds that quad, the constant goes
 * back to 4/3; the quad stays 16:9 and centred, pillarboxed. The Lua binding
 * is called through the function table, so it is found by name. */
extern "C" void ppu_register_function(uint64_t,void(*)(ppu_context*));
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
static uint32_t s_fmv_ui_const=0,s_fmv_ui_wide=0;
static void (*s_fmv_original)(ppu_context*)=nullptr;

static void fmv_screens_16x9(ppu_context* c)
{
    const uint32_t narrow=__builtin_bswap32(0x3FAAAAABu);
    memcpy(vm_base+s_fmv_ui_const,&narrow,4);
    s_fmv_original(c);
    while(g_trampoline_fn){auto fn=g_trampoline_fn;g_trampoline_fn=nullptr;fn(c);}
    memcpy(vm_base+s_fmv_ui_const,&s_fmv_ui_wide,4);
}

static void keep_fmv_16x9(uint32_t toc,uint32_t ui_const)
{
    const auto rd=[](uint32_t ea){uint32_t v;memcpy(&v,vm_base+ea,4);return __builtin_bswap32(v);};
    static const char name[]="SetScreensToFmv";
    const uint32_t end=toc+0x10000u;
    uint32_t code=0;unsigned hits=0;
    for(uint32_t at=0x10000;at+sizeof name<=end;++at) {
        if(memcmp(vm_base+at,name,sizeof name))continue;
        for(uint32_t ref=0x10000;ref+8<=end;ref+=4) {
            if(rd(ref)!=at)continue;
            const uint32_t opd=rd(ref+4);
            if(opd<0x10000||opd+8>end||rd(opd+4)!=toc)continue;
            code=rd(opd);++hits;
        }
    }
    void (*original)(ppu_context*)=nullptr;
    for(uint64_t k=0;hits==1&&k<function_table_count;++k)
        if(function_table[k].addr==code){original=function_table[k].func;break;}
    if(!original) {
        fprintf(stderr,"[aspect] Video.SetScreensToFmv not found (%u bindings); movies stay stretched\n",hits);
        return;
    }
    s_fmv_ui_const=ui_const;
    memcpy(&s_fmv_ui_wide,vm_base+ui_const,4);
    s_fmv_original=original;
    ppu_register_function(code,fmv_screens_16x9);
    printf("[aspect] full-screen movies kept at 16:9 (Video.SetScreensToFmv 0x%08X)\n",code);
}

/* True when the camera now renders num:den. Then the presenter fits that
 * aspect and the answer bars park past the wider edges. */
static bool apply_aspect_ratio(uint32_t entry,unsigned num,unsigned den)
{
    if(num*9==den*16)return false; // the game's own 16:9
    const float aspect=(float)num/(float)den;
    const auto rd=[](uint32_t ea){uint32_t v;memcpy(&v,vm_base+ea,4);return __builtin_bswap32(v);};
    // Masked code around each `lfs f1,d(r2)` (index 4): the virtual camera
    // setup and the Edge camera constructor.
    static const uint32_t patterns[2][9]={
        {0x2F800000u,0x40DE0000u,0x813F0000u,0x787C0020u,0xC0220000u,0x7F83E378u,0x81690008u,0x800B0000u,0xF8410028u},
        {0x78630020u,0x48000001u,0x60000000u,0x7FC3F378u,0xC0220000u,0x93BF0020u,0x48000001u,0x7E639B78u,0x7FC4F378u},
    };
    const uint32_t toc=rd(entry+4),code_end=entry&~3u;
    uint32_t data[2]{};
    for(unsigned k=0;k<2;++k) {
        unsigned hits=0;
        for(uint32_t at=0x10000;at+36<=code_end;at+=4) {
            unsigned i=0;
            while(i<9&&aspect_site_mask(rd(at+4*i))==patterns[k][i])++i;
            if(i<9)continue;
            data[k]=toc+(uint32_t)(int32_t)(int16_t)(rd(at+16)&0xFFFF);
            ++hits;
        }
        if(hits!=1||rd(data[k])!=0x3FE38E39u) {
            fprintf(stderr,"[aspect] camera site %u not found in this EBOOT (%u matches); staying at 16:9\n",k,hits);
            return false;
        }
    }
    uint32_t bits;memcpy(&bits,&aspect,4);bits=__builtin_bswap32(bits);
    for(uint32_t ea:data)memcpy(vm_base+ea,&bits,4);
    // 2D screens (menus, question text, scores): the UI camera is built from a
    // 640x480 canvas and a 4/3 constant, which stretched with the wider view.
    // Its `lfs f3,d(r2)` (index 6) before the tail call to the ortho builder;
    // widening the constant by the same factor keeps the UI centred, at its
    // own proportions, inside the 16:9 middle of the screen.
    static const uint32_t ui_pattern[10]={0x7F63DB78u,0xEB810080u,0xEB610078u,0x7C0803A6u,0xEBA10088u,
                                          0x382100A0u,0xC0620000u,0xC0220000u,0xC0420000u,0x48000000u};
    uint32_t ui_const=0;unsigned ui_hits=0;
    for(uint32_t at=0x10000;at+40<=code_end;at+=4) {
        unsigned i=0;
        while(i<10&&aspect_site_mask(rd(at+4*i))==ui_pattern[i])++i;
        if(i<10)continue;
        ui_const=toc+(uint32_t)(int32_t)(int16_t)(rd(at+24)&0xFFFF);
        ++ui_hits;
    }
    if(ui_hits==1&&rd(ui_const)==0x3FAAAAABu) {
        const float ui_aspect=4.0f/3.0f*(aspect/(16.0f/9.0f));
        uint32_t ui_bits;memcpy(&ui_bits,&ui_aspect,4);ui_bits=__builtin_bswap32(ui_bits);
        memcpy(vm_base+ui_const,&ui_bits,4);
        printf("[aspect] UI canvas aspect %.4f (4:3 constant at 0x%08X)\n",ui_aspect,ui_const);
        if(aspect>16.0f/9.0f)keep_fmv_16x9(toc,ui_const);
    } else {
        fprintf(stderr,"[aspect] UI camera site not found (%u matches); 2D screens stay stretched\n",ui_hits);
    }
    ps3_host_set_present_aspect(num,den);
    build_answer_bar_patches(ppu_vfs_root,aspect);
    printf("[aspect] camera aspect %u:%u = %.4f (16:9 constants at 0x%08X 0x%08X)\n",num,den,aspect,data[0],data[1]);
    return true;
}

/* ---------------------------------------------------------------------------
 * VFS root
 * -----------------------------------------------------------------------*/
/* Derive the directory holding PS3_GAME from the EBOOT path
 * <root>/PS3_GAME/USRDIR/EBOOT.elf -> <root>. $PS3_VFS_ROOT overrides. */
static char s_vfs_root[1024];

static void derive_vfs_root(const char* eboot)
{
    const char* env = getenv("PS3_VFS_ROOT");
    if (env && *env) { ppu_vfs_root = env; return; }

    strncpy(s_vfs_root, eboot, sizeof s_vfs_root - 1);
    for (char* p = s_vfs_root; *p; p++) if (*p == '\\') *p = '/';
    /* strip EBOOT.elf, USRDIR and PS3_GAME */
    for (int i = 0; i < 3; i++) { char* s = strrchr(s_vfs_root, '/'); if (s) *s = 0; }
    if (!s_vfs_root[0]) strcpy(s_vfs_root, ".");
    ppu_vfs_root = s_vfs_root;
}

/* ---------------------------------------------------------------------------
 * Guest VM
 * -----------------------------------------------------------------------*/
#ifdef _WIN32
/* Demand-paging for the flat VM: reserve the whole 4 GB guest space, which
 * costs no commit, and commit each 64 KB page on first access. Every 32-bit
 * guest offset is then valid, so a garbage guest pointer reads zero instead of
 * killing the process. Faults outside the arena fall through untouched. */
static LONG WINAPI vm_commit_veh(EXCEPTION_POINTERS* ep)
{
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
        ULONG_PTR fault = ep->ExceptionRecord->ExceptionInformation[1];
        uintptr_t base  = (uintptr_t)vm_base;
        if (vm_base && fault >= base && fault < base + VM_SIZE) {
            void* page = (void*)(fault & ~(uintptr_t)0xFFFF);
            if (VirtualAlloc(page, 0x10000, MEM_COMMIT, PAGE_READWRITE))
                return EXCEPTION_CONTINUE_EXECUTION;
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

static bool alloc_guest_vm(void)
{
#ifdef _WIN32
    AddVectoredExceptionHandler(1, vm_commit_veh);
    vm_base = (uint8_t*)VirtualAlloc(NULL, VM_SIZE, MEM_RESERVE, PAGE_READWRITE);
    ppu_vm_size = 0;              /* the whole space is backed; no OOB guard needed */
#else
    /* No vectored exception handlers off Windows, so the arena is mapped up
     * front and lazily backed by the OS: only pages the title touches cost
     * anything. It stops below the 0xE0000000 mark, so ppu_vm_size arms the
     * loader's bounds check for what is left.
     *
     * mmap, not calloc: vm_commit() hands vm_base + addr to mprotect, which
     * takes page-aligned addresses only. glibc serves an allocation this big
     * from its own mmap chunk and returns a pointer 16 bytes past the page
     * start, so every commit failed with EINVAL and sys_memory_allocate
     * answered ENOMEM to every call. mmap's base is page-aligned and zeroed. */
    void* p = mmap(NULL, 0xE0000000u, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    vm_base = (p == MAP_FAILED) ? nullptr : (uint8_t*)p;
    ppu_vm_size = 0xE0000000u;
#endif
    return vm_base != nullptr;
}

/* ---------------------------------------------------------------------------
 * Main
 * -----------------------------------------------------------------------*/
static void harness_guest_caller(uint32_t opd, uint64_t a0, uint64_t a1,
                                 uint64_t a2, uint64_t a3, uint64_t a4,
                                 uint64_t a5, uint64_t a6, uint64_t a7)
{
    ppu_guest_call(opd, a0, a1, a2, a3, a4, a5, a6, a7);
}

#include "pc_runtime.h"
#include "pc_overlay.h"
#include "answer_hints.h"
#include "spu_interp_counts.h"
static int report_replay_interpreter_counts()
{
    if (!spu_interp_counts_enabled()) return 0;
    /* Offline replay is synchronous and returns before any game workers boot.
     * All interpreter writers are quiescent here; live runs use the observer. */
    spu_interp_count_row rows[SPU_INTERP_COUNT_CAPACITY];
    spu_interp_count_info info;
    const size_t count = spu_interp_counts_read(rows, SPU_INTERP_COUNT_CAPACITY, &info);
    fprintf(stderr, "[spu-interp-exact] replay enabled=%d flags=%u unbucketed=%llu total=%llu buckets=%zu\n",
            info.enabled, info.flags, (unsigned long long)info.unbucketed_steps,
            (unsigned long long)info.total, count);
    if (info.enabled != 1 || info.flags || info.unbucketed_steps || count > SPU_INTERP_COUNT_CAPACITY)
        return 74;
    for (size_t i = 0; i < count; ++i)
        fprintf(stderr, "[spu-interp-exact] image=%d page=0x%05X steps=%llu\n",
                rows[i].image, rows[i].page, (unsigned long long)rows[i].steps);
    return 0;
}
extern "C" void buzz_print_runtime_defaults();
#ifdef __APPLE__
static DWORD WINAPI run_macos_guest(LPVOID argument)
{
    const auto entry = *static_cast<const uint32_t*>(argument);
    const int rc = ppu_run(entry, STACK_TOP);
    printf("\n[boot] ppu_run returned %d (entry function unwound)\n", rc);
    // Closing the window or ending the guest terminates the whole runner.
    exit_host_process(g_sys_process_exit_called ? static_cast<int>(g_sys_process_exit_code) : 0);
}
#endif
#ifdef __ANDROID__
extern "C" int buzz_android_apply_diagnostic_affinity();
extern "C" void buzz_android_apply_cpu_policy();
extern "C" const char* buzz_android_cpu_policy_summary();
#ifdef BUZZ_ANDROID_GAME_MODULE
std::string buzz_game_module_load();
#endif
extern "C" __attribute__((visibility("default"))) int SDL_main(int argc, char** argv)
#else
#ifdef BUZZ_STANDALONE
static bool is_elf_argument(const char* arg) {
    if (!*arg || *arg == '-') return false;

    const std::filesystem::path path(arg);
    auto ext = path.extension().string();
    for (char& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (ext == ".elf") return true; // Let the loader report a missing or invalid explicit ELF.

    // A caller can also supply an ELF under a different name. Other launcher
    // arguments, including paths to unrelated files, leave the prepared game selected.
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) return false;
    char magic[4];
    std::ifstream file(path, std::ios::binary);
    return file.read(magic, sizeof(magic)) && memcmp(magic, "\x7f" "ELF", sizeof(magic)) == 0;
}

static std::filesystem::path launcher_data_path() {
#ifdef _WIN32
    const auto* data = _wgetenv(L"RECOMPLAUNCHER_DATA");
#else
    const auto* data = getenv("RECOMPLAUNCHER_DATA");
#endif
    if (data && *data && std::filesystem::path(data).is_absolute())
        return std::filesystem::path(data);
    return {};
}

static bool has_managed_saves(const std::filesystem::path& base) {
    namespace fs = std::filesystem;
    if (base.filename() != "game")
        return false;
    const auto parent = base.parent_path();
    const auto data = launcher_data_path();
    std::error_code error;
    if (!data.empty())
        return fs::equivalent(parent, data, error);
    return parent.filename() == "recompdata" &&
           fs::is_regular_file(parent.parent_path() / "build-files/release-sources.json", error);
}

static bool redirect_game_log(const std::filesystem::path& base) {
    namespace fs = std::filesystem;
    const auto data = launcher_data_path();
    auto install = base.parent_path();
    if (base.filename() == "dist" && install.filename() == "build-files")
        install = install.parent_path();
    if (!data.empty())
        install = data;
    else {
#ifdef _WIN32
        DWORD console_processes[2];
        if (GetConsoleProcessList(console_processes, 2) > 1)
            return false;
#else
        if (isatty(STDERR_FILENO))
            return false;
#endif
    }
    const auto logs = install / "logs";
    std::error_code error;
    fs::create_directories(logs, error);
    if (error)
        return false;

    const auto path = logs / "buzz-game.log";
#ifdef _WIN32
    FILE* file = nullptr;
#ifdef BUZZ_REVIVAL
    file = _wfsopen(path.c_str(), L"wb", _SH_DENYWR);
    if (!file)
#else
    if (_wfopen_s(&file, path.c_str(), L"wb") != 0)
#endif
        return false;
    // Detached Windows processes can have FILE streams without CRT descriptors.
    FILE* unused = nullptr;
    if (_fileno(stderr) < 0)
        _wfreopen_s(&unused, L"NUL", L"wb", stderr);
    if (_fileno(stdout) < 0)
        _wfreopen_s(&unused, L"NUL", L"wb", stdout);
    const bool redirected = _fileno(stderr) >= 0 && _dup2(_fileno(file), _fileno(stderr)) == 0;
    if (redirected && _fileno(stdout) >= 0)
        (void)_dup2(_fileno(file), _fileno(stdout));
#else
    FILE* file = fopen(path.c_str(), "w");
    if (!file)
        return false;
    const bool redirected = dup2(fileno(file), STDERR_FILENO) >= 0;
    if (redirected)
        (void)dup2(fileno(file), STDOUT_FILENO);
#endif
    fclose(file);
    return redirected;
}
#endif

int main(int argc, char** argv)
#endif
{
    buzz_pc_wait_for_restart(); // a copy started by SAVE AND RESTART
#ifdef __ANDROID__
    if(!buzz_android_apply_diagnostic_affinity()) {
        // No Vulkan driver has run: a rejected diagnostic CPU constraint is
        // not evidence that the selected app-private driver crashed.
        if(const char* pending=std::getenv("BUZZ_ANDROID_GPU_PENDING"))std::remove(pending);
        std::fprintf(stderr,"[boot] requested diagnostic CPU mask unavailable; game not started\n");
        return 3;
    }
    // Ordinary launches: keep the heavy threads off the efficiency cores.
    buzz_android_apply_cpu_policy();
#ifdef BUZZ_ANDROID_GAME_MODULE
    // Split build: the lifted game is a device-built module; nothing below
    // may touch the function table or game hooks before it is loaded.
    if (const std::string error = buzz_game_module_load(); !error.empty()) {
        std::fprintf(stderr, "[boot] %s\n", error.c_str());
        // No Vulkan driver has run: a missing or mismatched game module is
        // not evidence that the selected app-private driver crashed.
        if (const char* pending = std::getenv("BUZZ_ANDROID_GPU_PENDING")) std::remove(pending);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Buzz!", error.c_str(), nullptr);
        return 4;
    }
#endif
#endif
#if defined(BUZZ_STANDALONE) && !defined(__ANDROID__)
    const bool show_defaults = argc > 1 && std::any_of(argv + 1, argv + argc, [](const char* arg) {
        return strcmp(arg, "--runtime-defaults") == 0;
    });
#else
    const bool show_defaults = argc == 2 && strcmp(argv[1], "--runtime-defaults") == 0;
#endif
    if (show_defaults) {
        buzz_print_runtime_defaults();
        return 0;
    }
#ifdef __ANDROID__
    const char* elf = nullptr;
#elif defined(BUZZ_STANDALONE)
    const char* elf = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (is_elf_argument(argv[i])) {
            elf = argv[i];
            break;
        }
    }
#else
    const char* elf = argc > 1 ? argv[1] : nullptr;
#endif
#if defined(BUZZ_STANDALONE)
    if (!elf) {
        namespace fs = std::filesystem;
        try {
#ifdef _WIN32
            wchar_t executable[32768];
            const DWORD length = GetModuleFileNameW(nullptr, executable, 32768);
            if (!length || length == 32768) throw std::runtime_error("Cannot locate the game executable.");
            const auto executable_path = fs::path(executable);
#elif defined(__ANDROID__)
            const char* files = SDL_AndroidGetInternalStoragePath();
            if (!files || !*files) throw std::runtime_error("Cannot locate the app files directory.");
            const auto base = fs::path(files);
#elif defined(__APPLE__)
            uint32_t capacity = 0;
            char unused = 0;
            _NSGetExecutablePath(&unused, &capacity);
            std::vector<char> executable(capacity);
            if (_NSGetExecutablePath(executable.data(), &capacity) != 0)
                throw std::runtime_error("Cannot locate the game executable.");
            const auto base = fs::canonical(executable.data()).parent_path();
#else
            const auto base = fs::read_symlink("/proc/self/exe").parent_path();
#endif
#ifdef _WIN32
            const auto base = executable_path.parent_path();
#endif
            const auto runtime = base / "runtime";
            if (!fs::is_regular_file(runtime / "EBOOT.elf") ||
                !fs::is_regular_file(runtime / "disc/PS3_GAME/PARAM.SFO") ||
                !fs::is_directory(runtime / "dev_flash"))
                throw std::runtime_error("The prepared runtime folder is missing or incomplete. Run BuzzPrepare.");
            fs::current_path(runtime);
            // Keep the handle open until process exit to guard local saves/settings.
#ifdef _WIN32
            if (CreateFileW(L".game.lock", GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, nullptr) == INVALID_HANDLE_VALUE)
                throw std::runtime_error("This copy is already running or its runtime folder is not writable.");
#else
            const int lock = open(".game.lock", O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_WRONLY, 0600);
            if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB) != 0)
                throw std::runtime_error("This copy is already running or its runtime folder is not writable.");
#endif
            fs::create_directories("dev_hdd0");
            fs::create_directories("dev_hdd1");
#ifdef _WIN32
            const auto set_path = _putenv_s;
#else
            const auto set_path = [](const char* name, const char* value) { return setenv(name,value,1); };
#endif
            if (set_path("PS3_VFS_ROOT", "disc") || set_path("PS3_DISC_ROOT", "disc") ||
                set_path("PS3_DEV_FLASH", "dev_flash") || set_path("PS3_HDD0_ROOT", "dev_hdd0") ||
                set_path("PS3_HDD1_ROOT", "dev_hdd1"))
                throw std::runtime_error("Cannot configure the local game folders.");
#ifndef __ANDROID__
            // Keep launcher restores independent of the directory published by setup.
            if (has_managed_saves(base) && set_path("PS3_GAMEDATA_ROOT", "../../saves"))
                throw std::runtime_error("Cannot configure the RecompLauncher saves folder.");
#endif
            elf = "EBOOT.elf";
#if defined(__ANDROID__)
            (void)freopen("game.log", "w", stdout);
            (void)freopen("game-error.log", "w", stderr);
#elif defined(_WIN32)
            DWORD console_processes[2];
            if (redirect_game_log(base) && GetConsoleProcessList(console_processes, 2) <= 1)
                ShowWindow(GetConsoleWindow(), SW_HIDE);
#else
            (void)redirect_game_log(base);
#endif
        } catch (const std::exception& error) {
            fprintf(stderr, "%s\n", error.what());
#ifdef _WIN32
            MessageBoxA(nullptr, error.what(), "Buzz! Quiz World", MB_OK | MB_ICONERROR);
#elif defined(__ANDROID__)
            __android_log_print(ANDROID_LOG_ERROR, "Buzz", "%s", error.what());
#endif
            return 2;
        }
    }
#endif
    /* Configure streams before their first use. Buffers must outlive all
     * guest/worker threads, including normal exit's final flush. A forced
     * kill may lose the tail; live crash debugging can opt out explicitly. */
#if defined(__linux__) && !defined(__ANDROID__)
    /* BUZZ_TIMER_SLACK_NS: timer slack for every thread created from here
     * (inherited). Guest polls such as usleep(15) otherwise sleep ~65 us. */
    if (const char* slack = getenv("BUZZ_TIMER_SLACK_NS"); slack && *slack)
        prctl(PR_SET_TIMERSLACK, strtoul(slack, nullptr, 10), 0, 0, 0);
#endif
    static char stdout_buffer[64 * 1024];
    static char stderr_buffer[64 * 1024];
    const char* unbuffered = getenv("BUZZ_UNBUFFERED_LOG");
    const bool live_logs = unbuffered && strcmp(unbuffered, "1") == 0;
    setvbuf(stdout, live_logs ? nullptr : stdout_buffer,
            live_logs ? _IONBF : _IOFBF, sizeof stdout_buffer);
    setvbuf(stderr, live_logs ? nullptr : stderr_buffer,
            live_logs ? _IONBF : _IOFBF, sizeof stderr_buffer);
    /* Arm even when no interpreter is entered, so enabled-zero is explicit. */
    if (spu_interp_counts_enabled())
        fprintf(stderr, "[boot] exact interpreted-instruction counters enabled (diagnostic run)\n");
#if defined(BUZZ_SPU_AVX2) || defined(BUZZ_SPU_SSE41)
    // This TU remains baseline x86: reject incompatible CPUs before entering
    // lifted SPU code. The test includes OS AVX register-state support.
#ifndef _WIN32
    __builtin_cpu_init();
#endif
#ifdef BUZZ_SPU_AVX2
#ifdef _WIN32
    const bool spu_cpu_ok = IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE);
#else
    const bool spu_cpu_ok = __builtin_cpu_supports("avx2");
#endif
    if (!spu_cpu_ok) {
        fprintf(stderr, "This build needs AVX2. Rebuild with -SpuIsa sse2.\n");
        return 2;
    }
    fprintf(stderr, "[boot] lifted SPU helpers: AVX2 (CPU/OS support checked)\n");
#ifdef BUZZ_SPU_AVX512
    if(!buzz_avx512_host_supported()){
        fprintf(stderr,"This experimental build needs AVX512F/BW/VL and OS ZMM/opmask state. Rebuild with -SpuIsa avx2.\n");
        return 2;
    }
    fprintf(stderr,"[boot] experimental lifted SPU codegen: AVX512F/BW/VL (CPU + XCR0 checked)\n");
#endif
#ifdef BUZZ_SPU_NATIVE_RTZ
#ifdef _WIN32
    int feature_regs[4]; __cpuid(feature_regs,1);
    const bool fma_ok = (feature_regs[2] & (1 << 12)) != 0;
#else
    const bool fma_ok = __builtin_cpu_supports("fma");
#endif
    if (!fma_ok) { fprintf(stderr,"Native SPU arithmetic needs FMA. Rebuild without -NativeSpuFloat and -NativeImage40.\n"); return 2; }
    fprintf(stderr,"[boot] audited SPU arithmetic: FMA checked, exact fallback, image-scoped MXCSR\n");
#endif
#else
#ifdef _WIN32
    const bool spu_cpu_ok = IsProcessorFeaturePresent(PF_SSE4_1_INSTRUCTIONS_AVAILABLE);
#else
    const bool spu_cpu_ok = __builtin_cpu_supports("sse4.1");
#endif
    if (!spu_cpu_ok) {
        fprintf(stderr, "This build needs SSE4.1. Rebuild with -SpuIsa sse2.\n");
        return 2;
    }
    fprintf(stderr, "[boot] lifted SPU helpers: SSE4.1\n");
#endif
#endif
#ifdef _WIN32
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    SetUnhandledExceptionFilter(buzz_crash_report);
#endif
    if (!elf) {
        printf("usage: %s <PPU ELF>\n", argv[0]);
        return 2;
    }

#ifdef _WIN32
#pragma comment(lib, "winmm.lib")
    /* 1 ms timer resolution. The default granularity is about 15.6 ms, which
     * inflates every shorter wait the title makes and throttles the whole
     * thing. POSIX timers are already fine-grained. */
    timeBeginPeriod(1);
    buzz_configure_windows_qos();
#endif

    printf("=== Buzz! Quiz World experimental PS3Recomp runner ===\n");
    fprintf(stderr, "[boot] diagnostic logs: %s\n",
            live_logs ? "unbuffered (debug override)" : "64 KiB buffers, 5 s flush");
#ifdef __ANDROID__
    fprintf(stderr, "[boot] %s\n", buzz_android_cpu_policy_summary());
#endif

    if (!alloc_guest_vm()) {
        fprintf(stderr, "ERROR: could not allocate the guest address space\n");
        return 1;
    }

    /* Offline job corpus replay (port/job_corpus.cpp): no game boot. */
    if (const char* corpus = getenv("BUZZ_REPLAY_CORPUS")) {
        const int replay_result = buzz_job_corpus_replay(corpus);
        const int diagnostic_result = report_replay_interpreter_counts();
        return replay_result ? replay_result : diagnostic_result;
    }

    uint32_t entry = ppu_load_elf(elf);
    if (!entry) {
        fprintf(stderr, "ERROR: could not load %s\n", elf);
        return 1;
    }

    derive_vfs_root(elf);
    printf("[boot] VFS root: %s\n", ppu_vfs_root);

    ppu_recomp_register();   /* lifted function table -> address map */
    ps3_load_prx_modules();  /* this game's lifted system PRX, if it has any */
    ppu_hle_init();          /* firmware import NID -> HLE handlers */
#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__))
    buzz_register_trophy_bridge();
#endif
#ifdef BUZZ_REVIVAL
    // Install title-specific DNS ahead of the generic host socket handlers.
    extern void buzz_rpcn_register_dns();
    buzz_rpcn_register_dns();
#endif
    ppu_sysprx_register();   /* boot-critical CRT */
    buzz_register_question_packs();
    ppu_fs_register();       /* cellFs over the game directory */
    lv2_init_syscalls();     /* the lv2 syscall table */
#ifdef BUZZ_REVIVAL
    // LV2 has now initialized the guest allocator used for NP and DNS.
    extern bool buzz_rpcn_init();
    if (!buzz_rpcn_init()) return 1;
#endif
    if(!buzz_pc_runtime_init())return 1;
    {
        // Before any guest code runs: the camera constants and the read
        // patches for the answer bars' slides.
        const auto ratio=buzz_pc::aspect_ratio_size(buzz_pc_active_aspect_ratio());
        apply_aspect_ratio(entry,ratio.num,ratio.den);
    }
    buzz_register_overrides();
    // Phones and local controllers share automatic player slots.
    buzz_phone::host().set_occupancy(buzz_input_reserve_phone_slot,buzz_input_set_phone_slots,buzz_input_join_open);
    buzz_input_set_phone_release([](uint32_t mask,bool restored_only){
        buzz_phone::host().release_slots(mask,restored_only);
    });
    buzz_pc_phone_initialize(buzz_input_players(),buzz_input_remote);
    buzz_register_frame_limit();
    buzz_pc_overlay_register();
    buzz_hints::install(); // reads answer-board draws for the "button hints" setting

    /* Install the guest-callback hook, then start the frame clock. It no-ops
     * until the title registers its vblank and flip handlers during init. */
    g_ps3_guest_caller = harness_guest_caller;
#ifndef __APPLE__
    CreateThread(NULL, 4u * 1024 * 1024, frame_clock, NULL, 0, NULL);
#endif

    printf("\n[boot] dispatching entry OPD 0x%08X (stack top 0x%08X)\n\n",
           entry, STACK_TOP);
    fflush(stdout);
    fflush(stderr);

#ifdef __APPLE__
    // AppKit requires the window creation and event pump on the main thread.
    if (!CreateThread(NULL, 8u * 1024 * 1024, run_macos_guest, &entry, 0, NULL)) {
        fprintf(stderr, "Cannot start the guest thread.\n");
        return 1;
    }
    return frame_clock(nullptr);
#else
#ifdef _WIN32
    ps3_sampler_start(); /* opt-in PS3_SAMPLE; includes lifted SPU host map */
#endif
    int rc = ppu_run(entry, STACK_TOP);
    printf("\n[boot] ppu_run returned %d (entry function unwound)\n", rc);

    /* A title that called sys_process_exit never reaches this line: that path
     * ends in the host exit(). Getting here means the entry function returned
     * instead, so hand back the status the guest published if it published
     * one. Returning a hardcoded 0 would report success for a run that never
     * got anywhere. */
    return g_sys_process_exit_called ? (int)g_sys_process_exit_code : 0;
#endif
}
