#include "tv_video_simd.h"
#include <atomic>
#include <cstdio>

extern "C" int buzz_image7_mode;

extern "C" void tv_convert_video(spu_context* ctx) {
    const bool hit = buzz_image7_simd::try_convert(ctx);
    if (!hit) tv_video_reference(ctx);
    if (buzz_image7_mode == 2) {
        static std::atomic<unsigned> hits{0}, misses{0};
        unsigned n = ++(hit ? hits : misses);
        if (n == 1 || n % 10000 == 0)
            std::fprintf(stderr, "[quiztv-video] optimized=%u fallback=%u\n", hits.load(), misses.load());
    }
}
