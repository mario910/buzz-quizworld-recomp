#include "native_image7_simd.h"

bool buzz_image7_try_simd(spu_context* ctx, unsigned layout_pc)
{
    return buzz_image7_simd::try_convert(ctx, layout_pc == 0x8638);
}
