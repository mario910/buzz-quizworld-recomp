/* Host kernels for the BCES00305 EDGE layouts. Leave one iteration to the
 * generated epilogue to publish every live-out, including temporary GPRs. */
#pragma once
#pragma push_macro("return")
#undef return

extern int tv_jobs_enabled;

static inline uint32_t tv_be32(const uint8_t *p) {
    uint32_t w;
    memcpy(&w, p, 4);
    return __builtin_bswap32(w);
}

/* Entries are eight bytes (15-bit size, EA). The EA nibble is a byte
 * displacement in a quadword, not part of the rounded allocation size. */
static inline void tv_inputs(uint8_t *ls, u128 *desc, u128 *table, u128 *cursor,
                             u128 *index, unsigned count) {
    unsigned src = desc->_u32[0], dst = table->_u32[0], base = cursor->_u32[0];
    if (count < 2 || count > 26 || index->_u32[0] || (dst & 3) ||
        src > SPU_LS_SIZE - 256 || dst > SPU_LS_SIZE - count*4 ||
        !(dst + count*4 <= src || dst >= src+256)) return;
    for (unsigned i=0; i<count-1; ++i) {
        const uint8_t *p = ls + src + 48 + 8*i;
        uint32_t word = __builtin_bswap32(base | (p[7] & 15));
        memcpy(ls + dst + 4*i, &word, 4);
        base += ((tv_be32(p) & 0x7fff) + 15) & ~15u;
    }
    *desc = spu_ai(*desc, (count-1)*8);
    *table = spu_ai(*table, (count-1)*4);
    *index = spu_ai(*index, count-1);
    cursor->_u32[0] = base;
}

/* The Quiz TV palette has four columns per joint. Compose in guest order.
 * Translation is (x*X + z*Z) + (y*Y + T), with two fused adds. Regrouping
 * as a normal affine dot product changes the final bits under RTZ. */
static inline void tv_palette(spu_context *ctx, unsigned count, u128 reference,
                              u128 *offset, u128 *world, u128 *out, u128 *index) {
    if (index->_u32[0] || count < 2 || count > 1024) return;
    unsigned src = reference._u32[0] + offset->_u32[0];
    unsigned pose = world->_u32[0], dst = out->_u32[0];
    if ((src|pose|dst)&15 || src > SPU_LS_SIZE-count*64 ||
        pose > SPU_LS_SIZE-count*64 || dst > SPU_LS_SIZE-count*48) return;
    for (unsigned i=0; i<count-1; ++i,src+=64,pose+=64,dst+=48) {
        u128 x = spu_ls_read128(ctx, pose), y = spu_ls_read128(ctx, pose+16);
        u128 z = spu_ls_read128(ctx, pose+32), t = spu_ls_read128(ctx, pose+48);
        __m128 cols[4];
        for (unsigned c=0; c<4; ++c) {
            u128 v = spu_ls_read128(ctx, src+16*c);
            u128 a;
            u128 vx, vy, vz;
            for (int k=0; k<4; ++k) {
                vx._u32[k]=v._u32[0]; vy._u32[k]=v._u32[1]; vz._u32[k]=v._u32[2];
            }
            a = spu_fm(x, vx);
            u128 r = c==3 ? spu_fa(spu_fma(z,vz,a),spu_fma(y,vy,t))
                          : spu_fma(z,vz,spu_fma(y,vy,a));
            memcpy(&cols[c], &r, 16);
        }
        _MM_TRANSPOSE4_PS(cols[0],cols[1],cols[2],cols[3]);
        for (int k=0; k<3; ++k) {
            u128 row;
            memcpy(&row, &cols[k], 16);
            spu_ls_write128(ctx, dst+16*k, row);
        }
    }
    *offset = spu_ai(*offset, (count-1)*64);
    *world = spu_ai(*world, (count-1)*64);
    *out = spu_ai(*out, (count-1)*48);
    *index = spu_ai(*index, count-1);
}

/* Four interleaved streams of eight delta-coded 16-bit indices. Load the
 * next group before storing the current one, as the LS spans can overlap. */
static inline void tv_indices(spu_context *ctx, u128 *remaining, u128 *in,
    u128 *out, u128 *step, u128 *carry, u128 bias, u128 a, u128 b, u128 c, u128 d,
    u128 *x, u128 *y, u128 *z, u128 *w) {
    unsigned n = remaining->_u32[0];
    if (n < 2 || n > SPU_LS_SIZE/64) return;
    unsigned base[4] = {a._u32[0],b._u32[0],c._u32[0],d._u32[0]};
    u128 delta[4] = {*x,*y,*z,*w};
    for (unsigned i=0; i<n-1; ++i) {
        u128 next[4];
        for (unsigned k=0; k<4; ++k)
            next[k] = spu_sfh(bias,spu_ls_read128(ctx,base[k]+in->_u32[0]));
        for (unsigned k=0; k<4; ++k) {
            *carry = spu_ah(delta[k],*carry);
            spu_ls_write128(ctx,base[k]+out->_u32[0],*carry);
            delta[k] = next[k];
        }
        *in = spu_ai(*in,64);
        *out = spu_a(*out,*step);
        *step = spu_il(64);
    }
    *remaining = spu_ai(*remaining,-(int)(n-1));
    *x=delta[0]; *y=delta[1]; *z=delta[2]; *w=delta[3];
}
/* Image 39 transforms eight float4 positions per group. The guest pipeline
 * stores the preceding group while reading the next one. Keep that ordering
 * for in-place buffers and let its epilogue drain the last pending writes. */
static inline void tv_project(uint8_t *ls, u128 *count, u128 *src, u128 *dst, u128 *step,
    u128 x, u128 y, u128 z, u128 w, const u128 bases[8], u128 *pending[8], u128 *last[6]) {
    const unsigned n=count->_u32[0];
    if (n<2 || n>SPU_LS_SIZE/128) return;
    v8 acc[4], tail[4];
    for (unsigned k=0;k<4;k++) {
        acc[k]=v8_pair(*pending[k*2],*pending[k*2+1]);
        if(k) tail[k]=v8_pair(*last[k*2-2],*last[k*2-1]);
    }
    const v8 a=v8_bcast(x), b=v8_bcast(y), c=v8_bcast(z), d=v8_bcast(w);
    for (unsigned i=1;i<n;i++) {
        v8 pos[4];
        for (unsigned k=0;k<4;k++) {
            const unsigned p=src->_u32[0]+k*32;
            pos[k]=v8_ld2(ls,p,p+16);
        }
        for (unsigned k=0;k<4;k++) {
            const v8 value=k ? v8_fma(tail[k],d,acc[k]) : acc[k];
            v8_st2(ls,bases[k*2]._u32[0]+dst->_u32[0],bases[k*2+1]._u32[0]+dst->_u32[0],value);
            v8 r=v8_fm(pos[k],a);
            r=v8_fma(_mm256_shuffle_epi32(pos[k],0x39),b,r);
            acc[k]=v8_fma(_mm256_shuffle_epi32(pos[k],0x4e),c,r);
            tail[k]=_mm256_shuffle_epi32(pos[k],0x93);
        }
        acc[0]=v8_fma(tail[0],d,acc[0]);
        *src=spu_ai(*src,128);
        *dst=spu_a(*dst,*step);
        *step=spu_il(128);
    }
    for (unsigned k=0;k<4;k++) {
        tv_split(acc[k],pending[k*2],pending[k*2+1]);
        if(k) tv_split(tail[k],last[k*2-2],last[k*2-1]);
    }
    *count=spu_ai(*count,-(int)(n-1));
}
#pragma pop_macro("return")
