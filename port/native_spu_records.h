#pragma once
/* These helpers operate on owned LS with observation disabled. Each raw load
 * is captured at its original position, including when stores alias the source.
 * x86 uses SSSE3/SSE4.1, ARM64 uses NEON; both keep the same byte semantics. */
#if defined(__aarch64__)
#include <arm_neon.h>
typedef uint8x16_t RecordQuad;
#define BUZZ_SPU_RECORD_INSERT 1
#else
#include <immintrin.h>
typedef __m128i RecordQuad;
#if defined(__SSE4_1__)
#define BUZZ_SPU_RECORD_INSERT 1
#endif
#endif

static inline RecordQuad record_quad(const spu_context* ctx, unsigned address)
{
    const void* p = ctx->ls + (address & (SPU_LS_MASK & ~15u));
#if defined(__aarch64__)
    return vld1q_u8((const uint8_t*)p);
#else
    return _mm_loadu_si128((const __m128i*)p);
#endif
}
static inline u128 record_vector(RecordQuad bytes)
{
    u128 result;
    memcpy(&result, &bytes, sizeof result);
    return result;
}
#if defined(BUZZ_SPU_RECORD_INSERT)
/* A CWD/CWX selector inserts source word zero into a single destination word. */
static inline u128 record_insert_word(u128 a, u128 b, unsigned word)
{
#if defined(__aarch64__)
    uint32x4_t src, dst;
    memcpy(&src, &a, sizeof src);
    memcpy(&dst, &b, sizeof dst);
    const uint32_t value = vgetq_lane_u32(src, 0);
    switch (word) {
    case 0: dst = vsetq_lane_u32(value, dst, 0); break;
    case 1: dst = vsetq_lane_u32(value, dst, 1); break;
    case 2: dst = vsetq_lane_u32(value, dst, 2); break;
    default: dst = vsetq_lane_u32(value, dst, 3); break;
    }
    return record_vector(vreinterpretq_u8_u32(dst));
#else
    __m128 src, dst;
    memcpy(&src, &a, sizeof src);
    memcpy(&dst, &b, sizeof dst);
    switch (word) {
    case 0: dst = _mm_insert_ps(dst, src, 0x00); break;
    case 1: dst = _mm_insert_ps(dst, src, 0x10); break;
    case 2: dst = _mm_insert_ps(dst, src, 0x20); break;
    default: dst = _mm_insert_ps(dst, src, 0x30); break;
    }
    return record_vector(_mm_castps_si128(dst));
#endif
}
#endif
/* Big-endian words of a raw quad in register order. */
static inline u128 record_word_swap(RecordQuad raw)
{
#if defined(__aarch64__)
    return record_vector(vrev32q_u8(raw));
#else
    return record_vector(_mm_shuffle_epi8(raw, _mm_setr_epi8(3,2,1,0,7,6,5,4,11,10,9,8,15,14,13,12)));
#endif
}
static inline u128 record_rotated_quad(RecordQuad raw, unsigned shift)
{
#if defined(__aarch64__)
    static const uint8_t order[16] = {3,2,1,0,7,6,5,4,11,10,9,8,15,14,13,12};
    /* PSHUFB uses the low four index bits; TBL needs them masked. */
    const uint8x16_t index = vandq_u8(vaddq_u8(vld1q_u8(order), vdupq_n_u8((uint8_t)(shift & 15))), vdupq_n_u8(15));
    return record_vector(vqtbl1q_u8(raw, index));
#else
    const __m128i order = _mm_setr_epi8(3,2,1,0,7,6,5,4,11,10,9,8,15,14,13,12);
    const __m128i index = _mm_add_epi8(order, _mm_set1_epi8((char)(shift & 15)));
    return record_vector(_mm_shuffle_epi8(raw, index));
#endif
}

/* A radix pass repeatedly selects bytes from one quad. Bit 4 of a normal
 * selector is immaterial with identical sources. High selectors produce a
 * constant zero, all ones, or 0x80 according to the SPU SHUFB encoding. */
typedef struct { RecordQuad index, fill; } RadixSelector;
static inline RadixSelector radix_selector(u128 mask)
{
#if defined(__aarch64__)
    uint8x16_t c;
    memcpy(&c, &mask, sizeof c);
    const uint8x16_t kind = vandq_u8(c, vdupq_n_u8(0xE0));
    const uint8x16_t ones = vceqq_u8(kind, vdupq_n_u8(0xC0));
    const uint8x16_t high = vandq_u8(vceqq_u8(kind, vdupq_n_u8(0xE0)), vdupq_n_u8(0x80));
    /* Keep bit 7 (TBL then yields zero, as PSHUFB does) and the low four bits. */
    const RadixSelector result = {vandq_u8(veorq_u8(c, vdupq_n_u8(3)), vdupq_n_u8(0x8F)), vorrq_u8(ones, high)};
    return result;
#else
    __m128i c;
    memcpy(&c, &mask, sizeof c);
    const __m128i kind = _mm_and_si128(c, _mm_set1_epi8(-32));
    const __m128i ones = _mm_cmpeq_epi8(kind, _mm_set1_epi8(-64));
    const __m128i high = _mm_and_si128(_mm_cmpeq_epi8(kind, _mm_set1_epi8(-32)), _mm_set1_epi8(-128));
    const RadixSelector result = {_mm_xor_si128(c, _mm_set1_epi8(3)), _mm_or_si128(ones, high)};
    return result;
#endif
}
static inline u128 radix_select(u128 input, RadixSelector selector)
{
    RecordQuad bytes;
    memcpy(&bytes, &input, sizeof bytes);
#if defined(__aarch64__)
    return record_vector(vorrq_u8(vqtbl1q_u8(bytes, selector.index), selector.fill));
#else
    return record_vector(_mm_or_si128(_mm_shuffle_epi8(bytes, selector.index), selector.fill));
#endif
}
