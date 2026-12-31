#pragma once
#include <stdint.h>
#include <string.h>

/* Process-local texture keys. Keep the SDK's full byte coverage and odd
 * multiplier, but interleave 16 independent chains on the AVX2 build. */
__attribute__((target("avx2")))
static uint64_t tv_texture_key(const uint8_t *src, size_t bytes) {
    typedef uint64_t words4 __attribute__((vector_size(32)));
    const uint64_t prime = 1099511628211ULL;
    uint64_t h = 1469598103934665603ULL;
    words4 lanes[4];
    for (unsigned i = 0; i < 4; ++i)
        lanes[i] = (words4){4*i,4*i+1,4*i+2,4*i+3} ^ h;
    while (bytes >= 128) {
        #pragma clang loop unroll(full)
        for (unsigned i = 0; i < 4; ++i) {
            words4 data;
            memcpy(&data, src + 32*i, 32);
            lanes[i] = (lanes[i] ^ data) * prime;
        }
        src += 128;
        bytes -= 128;
    }
    for (unsigned i = 0; i < 4; ++i)
        for (unsigned j = 0; j < 4; ++j)
            h = (h ^ lanes[i][j]) * prime;
    while (bytes >= 8) {
        uint64_t word;
        memcpy(&word, src, 8);
        h = (h ^ word) * prime;
        src += 8;
        bytes -= 8;
    }
    while (bytes--) h = (h ^ *src++) * prime;
    return h;
}
