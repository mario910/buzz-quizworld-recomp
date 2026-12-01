#pragma once

#include <stdint.h>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif
#include <string.h>

// Keep the variable-length copy shared across specialized descriptor slots.
static __attribute__((noinline)) void buzz_spurs_geometry_variable_copy(
    uint8_t* dst,const uint8_t* src,uint32_t size)
{
    if (size>=512) {
        while (size>=1024) {
            __builtin_memcpy_inline(dst,src,1024);
            dst+=1024; src+=1024; size-=1024;
        }
        if (size>=512) {
            __builtin_memcpy_inline(dst,src,512);
            dst+=512; src+=512; size-=512;
        }
        while (size>=128) {
            __builtin_memcpy_inline(dst,src,128);
            dst+=128; src+=128; size-=128;
        }
        if (size) memcpy(dst,src,size);
        return;
    }
    // Copy unlisted small aligned lengths in fixed-size pieces.
    if (size&15u) {
        memcpy(dst,src,size);
        return;
    }
    if (size&256u) {
        __builtin_memcpy_inline(dst,src,256); dst+=256; src+=256;
    }
    // Each set bit contributes one disjoint chunk of the requested length.
    if (size&128) { __builtin_memcpy_inline(dst,src,128); dst+=128; src+=128; }
    if (size&64)  { __builtin_memcpy_inline(dst,src,64);  dst+=64;  src+=64;  }
    if (size&32)  { __builtin_memcpy_inline(dst,src,32);  dst+=32;  src+=32;  }
    if (size&16)    __builtin_memcpy_inline(dst,src,16);
}

/* Common input sizes in the 21-entry geometry list. Constant sizes let
 * the NDK emit fixed loads and stores. The inline builtin prevents LLVM from
 * merging these arms back into one variable-size libc call. The caller
 * validates the span and handles padding. */
static __attribute__((noinline)) void buzz_spurs_geometry_input_copy(uint8_t* dst, const uint8_t* src, uint32_t size)
{
    switch (size) {
    case 16:  __builtin_memcpy_inline(dst, src, 16);  break;
    case 32:  __builtin_memcpy_inline(dst, src, 32);  break;
    case 48:  __builtin_memcpy_inline(dst, src, 48);  break;
    case 64:  __builtin_memcpy_inline(dst, src, 64);  break;
    case 128: __builtin_memcpy_inline(dst, src, 128); break;
    case 208: __builtin_memcpy_inline(dst, src, 208); break;
    case 240: __builtin_memcpy_inline(dst, src, 240); break;
    default: buzz_spurs_geometry_variable_copy(dst,src,size); break;
    }
}

/* Image 41 uses exactly 21 entries. The adapter supplies the SDK reader,
 * including its 32-bit guest address arithmetic. Return aligned bytes used. */
static inline uint32_t buzz_spurs_stage_geometry_inputs(
    uint8_t* ls, const uint8_t* vm, uint32_t io, uint32_t ls_size,
    uint32_t list, int lazy_zero, uint64_t (*read_entry)(uint32_t))
{
    if (!io || io > ls_size) return 0;
    uint32_t cursor = io;
#pragma clang loop unroll(full)
    for (unsigned i = 0; i < 21; ++i) {
        const uint64_t entry = read_entry(list + 8u * i);
        const uint32_t size = (entry >> 32) & 0x7fffu;
        const uint32_t ea = (uint32_t)entry;
        if (!size || !ea) continue;
        if ((uint64_t)cursor + size > ls_size) break;
        // These slots have stable sizes in this job family. Always check the live descriptor.
        if (i==0 && size==208) {
            __builtin_memcpy_inline(ls+cursor,vm+ea,208);
            cursor+=208;
            continue;
        } else if ((i==1 || i==20) && size==32) {
            __builtin_memcpy_inline(ls+cursor,vm+ea,32);
            cursor+=32;
            continue;
        } else if ((i==2 || i==16) && size==16) {
            __builtin_memcpy_inline(ls+cursor,vm+ea,16);
            cursor+=16;
            continue;
        } else if (i==14 && size==128) {
            __builtin_memcpy_inline(ls+cursor,vm+ea,128);
            cursor+=128;
            continue;
        } else if (i==15 && size==64) {
            __builtin_memcpy_inline(ls+cursor,vm+ea,64);
            cursor+=64;
            continue;
        }
        if (i==1 && size==48) {
            __builtin_memcpy_inline(ls+cursor,vm+ea,48);
            cursor+=48;
            continue;
        }
        if (i==8 && size==240) {
            __builtin_memcpy_inline(ls+cursor,vm+ea,240);
            cursor+=240;
            continue;
        }
        buzz_spurs_geometry_input_copy(ls + cursor, vm + ea, size);
        cursor+=size;
        const uint32_t padding=(-size)&15u;
        if (padding) {
            if (lazy_zero) memset(ls+cursor,0,padding);
            cursor+=padding;
        }
    }
    return cursor - io;
}

/* The SDK parks the job context immediately before the descriptor at the
 * top of LS. Only the 256-byte geometry descriptor takes this path. */
static inline void buzz_spurs_geometry_descriptor256(
    uint8_t* ls, uint32_t context, uint32_t descriptor, uint32_t ls_size,
    const uint8_t* source, int clear)
{
    if (clear) {
        memset(ls+context, 0, descriptor-context);
        memset(ls+descriptor+256, 0, ls_size-descriptor-256);
    }
    __builtin_memcpy_inline(ls+descriptor, source, 256);
}

// In the SDK's 64-byte context + 1024-byte descriptor window, only bytes
// [64,320) are copied. The cache pointers at offsets 4..19 are zero even
// when LS clearing is disabled. Keep the fixed zero ranges inline on ARM.
static inline void buzz_spurs_geometry_io_context256(
    uint8_t* context, const uint8_t* source, int clear, uint32_t io)
{
    if (clear) {
        __builtin_memset_inline(context, 0, 64);
        __builtin_memset_inline(context + 320, 0, 768);
    } else {
        memset(context + 4, 0, 16);
    }
    __builtin_memcpy_inline(context + 64, source, 256);
    context[0] = (uint8_t)(io >> 24);
    context[1] = (uint8_t)(io >> 16);
    context[2] = (uint8_t)(io >> 8);
    context[3] = (uint8_t)io;
}

// The SDK computes the reusable prefix, region bounds and deferred-zero
// cursor. Specialize only the live byte counts of the image-41 transfers.
static inline void buzz_spurs_copy_job_image(uint8_t* dst, const uint8_t* src, uint32_t bytes, int image)
{
#if defined(__aarch64__)
    // The EU geometry image has 461 complete 128-byte groups. Source and
    // destination may be unaligned. Other image sizes use the SDK copy path.
    if (image == 41 && bytes == 59008) {
        for (unsigned at = 0; at < 59008; at += 128) {
            const uint8x16x4_t first = vld1q_u8_x4(src + at);
            const uint8x16x4_t next = vld1q_u8_x4(src + at + 64);
            vst1q_u8_x4(dst + at, first);
            vst1q_u8_x4(dst + at + 64, next);
        }
        return;
    }
#elif defined(__x86_64__) || defined(_M_X64)
    // A fixed two-cache-line transfer permits unaligned native vector loads
    // and stores. The runtime TU keeps its existing x86 ISA requirements.
    if (image == 41 && bytes == 59008) {
        for (unsigned at = 0; at < 59008; at += 128)
            __builtin_memcpy_inline(dst + at, src + at, 128);
        return;
    }
#endif
    if (image == 41 && bytes == 640) __builtin_memcpy_inline(dst, src, 640);
    else memcpy(dst, src, bytes);
}

static inline void buzz_spurs_zero_job_region(uint8_t* dst, uint32_t bytes, int image)
{
    if (image == 41 && bytes == 256) __builtin_memset_inline(dst, 0, 256);
    else if (image == 41 && bytes == 384) __builtin_memset_inline(dst, 0, 384);
    else memset(dst, 0, bytes);
}
