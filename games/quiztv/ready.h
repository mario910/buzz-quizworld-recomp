// Only these audited Quiz TV and Brain loops call usleep(10) and then re-read
// a completion word. Nothing is written here. The original PPU comparison
// still decides whether the loop can advance, including on timeout.
#pragma once
#include <stdint.h>

typedef struct {
    uint32_t ea, width;
    uint64_t expected;
} TvCompletion;

static inline TvCompletion tv_completion(uint32_t lr, uint64_t r0, uint64_t r10,
                                         uint64_t r30, uint32_t vm_size) {
    uint64_t ea;
    uint32_t width = 8;
    uint64_t expected = 1;
    switch (lr) {
#if defined(TV_BRAIN_COMPLETION)
        case 0x0003BF1C:
        case 0x0003C04C:
        case 0x0003C570:
            ea = (uint32_t)r30 + 0x1020ull;
            break;
        case 0x0005F4A4:
        case 0x0005197C:
#elif !defined(TV_NO_COMPLETION)
        case 0x0003C11C:
        case 0x0003C24C:
        case 0x0003C770:
            ea = (uint32_t)r30 + 0x1020ull;
            break;
        case 0x00076118:
            ea = (uint32_t)r30 + 0x10a0ull;
            break;
        case 0x0005EFF0:
        case 0x00050AE0:
#endif
#ifndef TV_NO_COMPLETION
            ea = (uint32_t)r10;
            expected = (uint32_t)r0;
            width = 4;
            break;
#endif
        default: return (TvCompletion){0};
    }
    if (ea < 0x10000 || ea >= 0xe0000000 || (ea & (width-1)) ||
        (vm_size && ea+width > vm_size)) return (TvCompletion){0};
    return (TvCompletion){(uint32_t)ea, width, expected};
}

static inline int tv_completion_ready(const uint8_t *base, TvCompletion c) {
    if (c.width == 4)
        return __builtin_bswap32(__atomic_load_n((const uint32_t*)(base+c.ea),
                                                 __ATOMIC_ACQUIRE)) == c.expected;
    if (c.width == 8)
        return __builtin_bswap64(__atomic_load_n((const uint64_t*)(base+c.ea),
                                                 __ATOMIC_ACQUIRE)) == c.expected;
    return 0;
}
