#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef TV_NO_HOST_LANES
enum { tv_host_lane = 0 };
#else
extern _Thread_local int tv_host_lane;
#endif

// Common EDGE packets on scheduled lanes. Constant lengths allow the
// compiler to issue vector stores directly into the mapped RSX buffer.
static inline void tv_host_payload(uint8_t *dst, const uint8_t *src, unsigned size) {
    switch (size) {
#define TV_PAYLOAD(n) case n: memcpy(dst+4, src+4, (n)-4); break
        TV_PAYLOAD(160);
        TV_PAYLOAD(176);
        TV_PAYLOAD(192);
        TV_PAYLOAD(224);
        TV_PAYLOAD(272);
#undef TV_PAYLOAD
        default: memcpy(dst+4, src+4, size-4); break;
    }
}

// The RSX may be parked on the first word of the destination. A mapped
// IO page and its guest page have identical low 20 address bits. A match
// is only a hint to order this copy, never permission to skip any bytes.
static inline int tv_publish_block(unsigned image, uint32_t ea, uint8_t *dst,
                                   const uint8_t *src, uint32_t size) {
#ifdef BUZZ_MUSIC_EDGE
    if (image != 37) return 0;
#else
    if (image != 34 && image != 39) return 0;
#endif
    if (size < 16 || (ea & 3u)) return 0;
    uint32_t old = __builtin_bswap32(__atomic_load_n((uint32_t *)dst, __ATOMIC_RELAXED));
    if ((old & 0xE0000003u) != 0x20000000u && (old & 0xE0000003u) != 1u) return 0;
    if (((old ^ ea) & 0xffffcu) != 0) return 0;
    uint32_t header;
    memcpy(&header, src, 4);
    if (tv_host_lane) tv_host_payload(dst, src, size);
    else memcpy(dst+4, src+4, size-4);
    __atomic_store_n((uint32_t *)dst, header, __ATOMIC_RELEASE);
    static _Thread_local unsigned seen;
    const unsigned bit = 1u << (image-34 + (tv_host_lane ? 8 : 0));
    if (!(seen & bit)) {
        seen |= bit;
        if (getenv("QUIZTV_FRAME_PROFILE"))
            fprintf(stderr, "[tv-publish] ordered image=%u size=%u host=%d\n", image, size, tv_host_lane);
    }
    return 1;
}
