// EXE-owned defaults, installed before constructors cache getenv() options.
#include <cstdio>
#include <cstdlib>
#include "runtime_defaults.h"
#include <cstring>

#ifndef BUZZ_RUNTIME_DEFAULTS
#define BUZZ_RUNTIME_DEFAULTS 0
#endif
#ifndef BUZZ_NATIVE_RUNTIME_PROFILE
#define BUZZ_NATIVE_RUNTIME_PROFILE "eu100-vulkan-native-v1"
#endif

namespace {
// disc_only: skipped when the Android split shell runs a 1.02 module.
struct Default { const char* name; const char* value; bool disc_only = false; };
constexpr Default defaults[] = {
#define X(name, value) {#name, value},
#define DISC_ONLY(name, value) {#name, value, true},
// Buzz offers a souvenir photo whenever the SDK exposes its virtual camera.
X(PS3_CAMERA, "0")
X(BUZZ_PRESENT_HOLD_MS, "0")
X(BUZZ_STUDIO_DETAIL, "balanced")
#if defined(BUZZ_STANDALONE) && !BUZZ_RUNTIME_DEFAULTS
#define BUZZ_COMMON_DEFAULTS_ONLY
#endif
#if BUZZ_RUNTIME_DEFAULTS || defined(BUZZ_STANDALONE) || defined(BUZZ_COMMON_DEFAULTS_ONLY)
#include "runtime_defaults.inc"
#endif
#if BUZZ_RUNTIME_DEFAULTS || defined(BUZZ_STANDALONE)
#ifdef BUZZ_DESKTOP_IMAGE39_NATIVE
// Deck ABBA 2026-11-13 (bounds + requests + checked FP): heavy menu +2.5%, reveal +3.3%.
X(SPURS_NATIVE_IMAGE39_FP, "1")
#endif
#if defined(BUZZ_SPURS_IDLE_SPIN_US) && BUZZ_SPURS_IDLE_SPIN_US >= 0
#define BUZZ_SPURS_STRINGIFY_IMPL(value) #value
#define BUZZ_SPURS_STRINGIFY(value) BUZZ_SPURS_STRINGIFY_IMPL(value)
// Install before the SDK caches its options. Explicit environment overrides
// still win independently for workers and the command-chain waiter.
X(SPURS_POOL_SPIN_US, BUZZ_SPURS_STRINGIFY(BUZZ_SPURS_IDLE_SPIN_US))
X(SPURS_JTS_SPIN_US, BUZZ_SPURS_STRINGIFY(BUZZ_SPURS_IDLE_SPIN_US))
#undef BUZZ_SPURS_STRINGIFY
#undef BUZZ_SPURS_STRINGIFY_IMPL
#endif
#ifdef BUZZ_STANDALONE
X(PS3_TITLE, "Buzz! Quiz World")
X(PAD_NO_KEYBOARD, "1")
X(BUZZ_OFFLINE, "1")
X(BUZZ_HIDE_PSN_STORE, "1")
X(RSX_SHADER_CACHE_DIR, "shader-cache")
#ifdef __APPLE__
X(BUZZ_METAL_DRAW_STATE_CACHE, "1")
#endif
#if defined(BUZZ_ARM64_IMAGE39_NEON) && !defined(BUZZ_DESKTOP_IMAGE39_NATIVE)
X(SPURS_NATIVE_IMAGE39_FP, "1")
#endif
#if defined(__APPLE__)
#ifdef BUZZ_ARM64_IMAGE39_NEON
X(BUZZ_IMAGE7, "1")
X(BUZZ_IMAGE36, "1")
X(SPURS_NATIVE_EXTRA_FP, "1")
#endif
#ifdef BUZZ_GEOMETRY_ARM_NEON
X(BUZZ_STAGEF, "1")
#ifdef BUZZ_IMAGE39_NATIVE_BOUNDS
// Add image 39 bounds (bit 3) to transform and normalize (bits 1 and 2).
X(BUZZ_STAGEF_KERNELS, "14")
#else
X(BUZZ_STAGEF_KERNELS, "6")
#endif
#endif
#else
#if defined(BUZZ_GEOMETRY_ARM_NEON) && (defined(BUZZ_ANDROID_GAME_MODULE) || !defined(BUZZ_GEOMETRY_UPDATE_102))
DISC_ONLY(BUZZ_STAGEF, "1")
#ifdef BUZZ_ANDROID_IMAGE39_BOUNDS
// Also run the image 39 0x05D0 kernel (bit 3) that the bounds driver needs.
DISC_ONLY(BUZZ_STAGEF_KERNELS, "14")
#else
DISC_ONLY(BUZZ_STAGEF_KERNELS, "6")
#endif
#endif
#endif
#ifdef BUZZ_GEOMETRY_LS_DRIVER
#ifdef BUZZ_ANDROID_GEOMETRY_COMPARE
X(BUZZ_GEOMETRY_JOB, "2")
#else
X(BUZZ_GEOMETRY_JOB, "1")
#endif
X(BUZZ_GEOMETRY_JOB_LAYOUT, "1")
X(BUZZ_GEOMETRY_JOB_PUBLISH, "1")
X(BUZZ_GEOMETRY_JOB_VERTEX, "1")
#endif
#if (BUZZ_DISC_COMPLETION || defined(BUZZ_UPDATE_COMPLETION) || defined(BUZZ_ANDROID_GAME_MODULE)) && !BUZZ_RUNTIME_DEFAULTS
// Every split module carries the generated completion adapter (disc or 1.02).
X(BUZZ_NATIVE_COMPLETION, "2")
#endif
#endif
#endif
#if defined(BUZZ_UPDATE_COMPLETION) && !BUZZ_RUNTIME_DEFAULTS && !defined(BUZZ_STANDALONE)
// The common profile excludes job-specific defaults. Match the shipped
// completion mode. The lifted mode 0 hung 3 times in 52 boots.
X(BUZZ_NATIVE_COMPLETION, "2")
#endif
#undef DISC_ONLY
#undef X
};

int install_defaults() {
    // The split shell serves every version; the activity names the module's.
    const char* family = std::getenv("BUZZ_GAME_FAMILY");
    const bool update = family && std::strcmp(family, "quizworld-102-verified") == 0;
    for (const auto& option : defaults) {
        if (option.disc_only && update) continue;
        if (std::getenv(option.name)) continue;
#ifdef _WIN32
        if (_putenv_s(option.name, option.value)) return 1;
#else
        if (setenv(option.name, option.value, 0)) return 1;
#endif
    }
    return 0;
}

#if defined(__APPLE__) && defined(BUZZ_STANDALONE)
}
// Mach-O can run a different object's C++ initializers before this file's
// constructor. The first native option reader must see the same defaults as
// main, including when job_corpus.cpp is the first caller.
void buzz_ensure_runtime_defaults() {
    static const int result = install_defaults();
    if (result) std::abort();
}
namespace {
__attribute__((constructor(101))) void initialize() {
    buzz_ensure_runtime_defaults();
}
#elif defined(_MSC_VER)
// MSVC exe_common.inl initializes the narrow environment in .CRT$XIAA.
// XIB follows that initialization and precedes ALL .CRT$XC* C++ constructors
// (including clang __attribute__((constructor)) in the linked runtime).
#pragma section(".CRT$XIB", long, read)
}
extern "C" {
__declspec(allocate(".CRT$XIB")) int (__cdecl* buzz_runtime_defaults_initializer)() = install_defaults;
}
// /OPT:REF must retain this otherwise unreferenced initializer.
#pragma comment(linker, "/include:buzz_runtime_defaults_initializer")
namespace {
#else
__attribute__((constructor(101))) void initialize() {
    if (install_defaults()) std::abort();
}
#endif
}

extern "C" void buzz_print_runtime_defaults() {
    std::printf("profile=%s\n", BUZZ_RUNTIME_DEFAULTS ? BUZZ_NATIVE_RUNTIME_PROFILE : "none");
    for (const auto& option : defaults) {
        const char* value = std::getenv(option.name);
        std::printf("%s=%s\n", option.name, value ? value : "<unset>");
    }
    std::fflush(stdout);
}
