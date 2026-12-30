#pragma push_macro("return")
#undef return
#include <stdatomic.h>
#include "native_stagef_avx2.h"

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
