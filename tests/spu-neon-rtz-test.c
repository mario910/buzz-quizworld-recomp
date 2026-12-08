/* Checked NEON single-precision helpers (port/spu_neon_rtz.h) against the
 * exact SPU lane helpers, run under the FPCR RZ+FZ scope the kernels use.
 * Operands cover every class: signed zeros, denormals, normals, max-finite
 * and SPU extended-range values (exponent 255), mixed per lane.
 * ARM64 only: tests/scripts/test-spu-neon-rtz.sh builds a static binary. */
#include "spu_helpers.h"
#include "spu_neon_rtz.h"
#include "spu_arm_fp_state.h"
#include <stdio.h>
#include <stdlib.h>

static uint32_t rng = 0x5eed1234u;
static uint32_t next(void)
{
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return rng;
}

static uint32_t operand(void)
{
    const uint32_t sign = next() & 0x80000000u, r = next();
    switch (next() % 10) {
    case 0: return sign;                                   /* +-0 */
    case 1: return sign | (r & 0x007fffffu);               /* denormal */
    case 2: return sign | 0x7f7fffffu;                     /* max finite */
    case 3: return sign | 0x7f800000u | (r & 0x007fffffu); /* exponent 255 */
    case 4: return sign | ((0x7eu + r % 2) << 23) | (r >> 9);   /* near overflow */
    case 5: return sign | ((1u + r % 2) << 23) | (r >> 9);      /* near underflow */
    case 6: return sign | (0x3f800000u + (r & 0xffu));     /* close to one: cancellation */
    default: return next();                                /* any bits */
    }
}

int main(void)
{
    const buzz_arm_fp_state saved = buzz_arm_fp_save();
    buzz_arm_fp_enter_rtz(saved);
    unsigned long long checked = 0;
    for (unsigned n = 0; n < 4000000; ++n) {
        u128 a, b, c;
        for (unsigned lane = 0; lane < 4; ++lane) {
            a._u32[lane] = operand(); b._u32[lane] = operand(); c._u32[lane] = operand();
        }
        if (n & 1) b = a;   /* x - x, x * x */
        const u128 r[6] = {spu_fa(a, b), spu_fs(a, b), spu_fm(a, b),
                           spu_fma(a, b, c), spu_fms(a, b, c), spu_fnms(a, b, c)};
        const u128 e[6] = {spu_fa_ref(a, b), spu_fs_ref(a, b), spu_fm_ref(a, b),
                           spu_fma_ref(a, b, c), spu_fms_ref(a, b, c), spu_fnms_ref(a, b, c)};
        for (unsigned lane = 0; lane < 4; ++lane) {
            const uint32_t x = a._u32[lane], y = b._u32[lane], z = c._u32[lane];
            for (unsigned op = 0; op < 6; ++op) {
                const uint32_t expect = e[op]._u32[lane];
                if (r[op]._u32[lane] != expect) {
                    buzz_arm_fp_restore(saved);
                    fprintf(stderr, "FAIL op=%u a=%08x b=%08x c=%08x expected=%08x actual=%08x\n",
                            op, x, y, z, expect, r[op]._u32[lane]);
                    return 1;
                }
                ++checked;
            }
        }
    }
    buzz_arm_fp_restore(saved);
    printf("PASS checked NEON fa/fs/fm/fma/fms/fnms: %llu lane results against exact SPU helpers\n", checked);
    return 0;
}
