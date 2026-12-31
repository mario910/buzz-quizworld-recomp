#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

// The RSX may be parked on the first word of the destination. A mapped
// IO page and its guest page have identical low 20 address bits. A match
// is only a hint to order this copy, never permission to skip any bytes.
static inline int tv_publish_block(unsigned image, uint32_t ea, uint8_t *dst,
                                   const uint8_t *src, uint32_t size) {
    if ((image != 34 && image != 39) || size < 16 || (ea & 3u)) return 0;
    uint32_t old = __builtin_bswap32(__atomic_load_n((uint32_t *)dst, __ATOMIC_RELAXED));
    if ((old & 0xE0000003u) != 0x20000000u && (old & 0xE0000003u) != 1u) return 0;
    if (((old ^ ea) & 0xffffcu) != 0) return 0;
    uint32_t header;
    memcpy(&header, src, 4);
    memcpy(dst+4, src+4, size-4);
    __atomic_store_n((uint32_t *)dst, header, __ATOMIC_RELEASE);
    static _Thread_local unsigned seen;
    const unsigned bit = 1u << (image-34);
    if (!(seen & bit)) {
        seen |= bit;
        if (getenv("QUIZTV_FRAME_PROFILE"))
            fprintf(stderr, "[tv-publish] ordered image=%u size=%u\n", image, size);
    }
    return 1;
}
