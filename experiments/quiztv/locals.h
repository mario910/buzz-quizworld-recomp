#pragma push_macro("return")
#undef return
#include <stdatomic.h>
#include "native_stagef_avx2.h"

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
