#pragma once
/* The mixer's radix-4 butterfly loop (image 1, EU 1.00 0x5048) with the SPU
 * registers held in locals. Same operations in the same order as the lift:
 * spu_fa/fs/fm/fma/fms are the exact software helpers, or the checked NEON
 * ones under spu_neon_rtz.h (the caller then provides the FPCR RZ+FZ scope).
 *
 * Runs the first `rounds` iterations. The guest loop decrements r22 before
 * its exit test, so it executes r22 + 1 iterations; the retained lifted loop
 * runs the last one and produces every outgoing scratch register. */
static inline void audio_fft_butterfly_local(spu_context* ctx, unsigned rounds)
{
    const u128 r23 = ctx->gpr[23], r24 = ctx->gpr[24], r25 = ctx->gpr[25];
    const u128 r26 = ctx->gpr[26], r27 = ctx->gpr[27], r28 = ctx->gpr[28];
    uint32_t a = ctx->gpr[16]._u32[0], b = ctx->gpr[17]._u32[0];
    uint32_t y = ctx->gpr[18]._u32[0], x = ctx->gpr[19]._u32[0];
    for (unsigned i = 0; i < rounds; ++i, a += 64, b += 64, y += 64, x += 64) {
        /* The four streams may overlap: every load precedes the first store. */
        const u128 r65 = spu_ls_read128(ctx, x);
        const u128 r67 = spu_ls_read128(ctx, a);
        const u128 r68 = spu_ls_read128(ctx, a + 0x20);
        const u128 r63 = spu_ls_read128(ctx, b);
        const u128 r66 = spu_ls_read128(ctx, b + 0x10);
        const u128 r64 = spu_ls_read128(ctx, b + 0x20);
        const u128 r61 = spu_ls_read128(ctx, y);
        const u128 r62 = spu_ls_read128(ctx, a + 0x10);
        const u128 r60 = spu_fs(r67, r68);
        const u128 r54 = spu_fa(r67, r68);
        const u128 r59 = spu_fs(r65, r66);
        const u128 r57 = spu_fa(r65, r66);
        const u128 r58 = spu_fa(r63, r64);
        const u128 r56 = spu_fs(r61, r62);
        const u128 r31 = spu_fs(r63, r64);
        const u128 r53 = spu_fa(r61, r62);
        const u128 r37 = spu_fa(r59, r60);
        const u128 r55 = spu_fs(r59, r60);
        const u128 r44 = spu_fs(r57, r58);
        const u128 r39 = spu_fa(r57, r58);
        const u128 r48 = spu_fs(r56, r31);
        const u128 r50 = spu_fs(r53, r54);
        const u128 r46 = spu_fa(r56, r31);
        const u128 r52 = spu_fm(r55, r27);
        const u128 r51 = spu_fm(r44, r25);
        const u128 r49 = spu_fm(r37, r23);
        const u128 r47 = spu_fm(r55, r28);
        const u128 r45 = spu_fm(r50, r25);
        const u128 r38 = spu_fm(r48, r23);
        const u128 r43 = spu_fa(r53, r54);
        const u128 r42 = spu_fms(r46, r28, r52);
        const u128 r41 = spu_fms(r50, r26, r51);
        const u128 r40 = spu_fms(r48, r24, r49);
        const u128 r13 = spu_fma(r46, r27, r47);
        const u128 r11 = spu_fma(r44, r26, r45);
        const u128 r36 = spu_fma(r37, r24, r38);
        spu_ls_write128(ctx, y, r43);
        spu_ls_write128(ctx, a + 0x10, r42);
        spu_ls_write128(ctx, a, r41);
        spu_ls_write128(ctx, a + 0x20, r40);
        spu_ls_write128(ctx, x, r39);
        spu_ls_write128(ctx, b, r11);
        spu_ls_write128(ctx, b + 0x10, r13);
        spu_ls_write128(ctx, b + 0x20, r36);
    }
    for (unsigned reg = 16; reg <= 19; ++reg)
        ctx->gpr[reg] = spu_ai(ctx->gpr[reg], (int)(64 * rounds));
    ctx->gpr[22] = spu_ai(ctx->gpr[22], -(int)rounds);
}
