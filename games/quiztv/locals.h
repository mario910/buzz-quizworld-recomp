#pragma push_macro("return")
#undef return
#include <stdatomic.h>
#include "native_stagef_avx2.h"

extern int tv_skin_simd;
extern int tv_edge_regions;

// Skinning uses the same permutation on several different source vectors.
// Both inputs of each SPU SHUFB are identical, so bit 4 is immaterial.
static inline void tv_skin_pair(u128 a, u128 b, u128 mask, u128 *lo, u128 *hi) {
    __m128i c;
    memcpy(&c, &mask, 16);
    __m128i index = _mm_xor_si128(c, _mm_set1_epi8(3));
    __m256i data = _mm256_shuffle_epi8(v8_pair(a,b), _mm256_broadcastsi128_si256(index));
    // PSHUFB already maps selectors 80..bf to zero.
    if (__builtin_expect(_mm_movemask_epi8(_mm_and_si128(c,_mm_slli_epi16(c,1))) != 0, 0)) {
        __m128i table = _mm_setr_epi8(0,0,0,0,0,0,-1,-128,0,0,0,0,0,0,0,0);
        __m128i kind = _mm_and_si128(_mm_srli_epi16(c,5),_mm_set1_epi8(7));
        data = _mm256_or_si256(data,_mm256_broadcastsi128_si256(_mm_shuffle_epi8(table,kind)));
    }
    memcpy(lo, &data, 16);
    memcpy(hi, (const char *)&data+16, 16);
}

// CUFLT 155 has no scale. The native stage runs under the SDK's MXCSR
// round-towards-zero scope. Retain the unsigned helper for high-bit lanes.
static inline void tv_skin_weights(u128 a, u128 b, u128 *lo, u128 *hi) {
    const __m256i v = v8_pair(a,b);
    if (__builtin_expect(_mm256_movemask_ps(_mm256_castsi256_ps(v)) != 0, 0)) {
        *lo = spu_cuflt(a,155);
        *hi = spu_cuflt(b,155);
        return;
    }
    const __m256 f = _mm256_cvtepi32_ps(v);
    memcpy(lo, &f, 16);
    memcpy(hi, (const char *)&f+16, 16);
}

/* PSHUFB ignores selector bits 4..6 and clears negative selectors.
 * Bit 4 picks the source, bits 5..7 index the special-byte table.
 * Mask the shifted index so an adjacent selector cannot set its sign. */
static inline u128 tv_shuffle(u128 a, u128 b, u128 c) {
    __m128i x, y, control;
    memcpy(&x, &a, 16);
    memcpy(&y, &b, 16);
    memcpy(&control, &c, 16);
    const __m128i index = _mm_xor_si128(control, _mm_set1_epi8(3));
    const __m128i select = _mm_slli_epi16(control, 3);
    const __m128i bytes = _mm_blendv_epi8(_mm_shuffle_epi8(x, index),
                                          _mm_shuffle_epi8(y, index), select);
    u128 out;
    if (__builtin_expect(!_mm_movemask_epi8(control), 1)) {
        memcpy(&out, &bytes, 16);
        return out;
    }
    const __m128i table = _mm_setr_epi8(0,0,0,0,0,0,-1,-128,0,0,0,0,0,0,0,0);
    const __m128i kind = _mm_and_si128(_mm_srli_epi16(control, 5), _mm_set1_epi8(7));
    const __m128i result = _mm_or_si128(bytes, _mm_shuffle_epi8(table, kind));
    memcpy(&out, &result, 16);
    return out;
}

/* Clip flags are the low bit of each guest halfword, most significant
 * halfword first. Each 32-bit word has reversed byte order on the host. */
static inline u128 tv_clip_bits(u128 flags) {
    __m128i v;
    memcpy(&v, &flags, 16);
    const __m128i order = _mm_setr_epi8(12,14,8,10,4,6,0,2,-1,-1,-1,-1,-1,-1,-1,-1);
    return spu_pref_u32(_mm_movemask_epi8(_mm_shuffle_epi8(_mm_slli_epi16(v,7),order)));
}

static inline void tv_split(v8 pair, u128 *lo, u128 *hi) {
    __m128i a = _mm256_castsi256_si128(pair);
    __m128i b = _mm256_extracti128_si256(pair, 1);
    memcpy(lo, &a, 16);
    memcpy(hi, &b, 16);
}

extern int tv_locals;
extern int tv_jobs_enabled;
static spu_context *tv_clone(spu_context *ctx) {
    spu_context *copy = malloc(sizeof(*copy));
    if (!copy) abort();
    memcpy(copy, ctx, sizeof(*copy));
    copy->ls = copy->ls_store;
    memcpy(copy->ls, ctx->ls, SPU_LS_SIZE);
    return copy;
}

static void tv_check(spu_context *live, spu_context *copy, int job, int line) {
    if (memcmp(live->ls, copy->ls, SPU_LS_SIZE) ||
        memcmp(live->gpr, copy->gpr, sizeof(live->gpr))) {
        fprintf(stderr, "[quiztv-locals] MISMATCH job=%d line=%d\n", job, line);
        abort();
    }
    fprintf(stderr, "[quiztv-locals] verified job=%d line=%d\n", job, line);
    free(copy);
}
#pragma pop_macro("return")
