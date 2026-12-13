// Native MPEG-1 picture decoder for the CRI Sofdec SPU task (cri_mpvps3spurs).
//
// Written from ISO/IEC 11172-2, not from the CRI code: sequence and picture
// headers, slices, macroblocks, VLCs, dequantization, IDCT and half-pel motion
// compensation. The output is a correct MPEG-1 decode; it is not required to
// be bit-identical to CRI's (IDCT rounding may differ by one level).
// The task adapter (native_cri_mpv.cpp) supplies the slices; memory access
// goes through Mem so the same code runs in the game and in offline tests.
//
// Mem must provide:
//   uint8_t  r8(uint32_t ea) const;                      // guest byte
//   void     w(uint32_t ea, const uint8_t* src, uint32_t n);
#pragma once
#include <cstdint>
#include <cstring>

namespace cri_mpv {

inline uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static const uint8_t kZigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

static const uint8_t kDefaultIntra[64] = {  // natural (row-major) order
    8, 16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37,
    19, 22, 26, 27, 29, 34, 34, 38, 22, 22, 26, 27, 29, 34, 37, 40,
    22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32, 35, 40, 48, 58,
    26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83};

// A variable-length code: bit pattern as a string of '0'/'1', and a value.
struct Code { const char* bits; int value; };

// B.1 macroblock_address_increment. 34 = stuffing, 35 = escape (+33).
static const Code kMbaInc[] = {
    {"1", 1}, {"011", 2}, {"010", 3}, {"0011", 4}, {"0010", 5}, {"00011", 6}, {"00010", 7},
    {"0000111", 8}, {"0000110", 9}, {"00001011", 10}, {"00001010", 11}, {"00001001", 12},
    {"00001000", 13}, {"00000111", 14}, {"00000110", 15}, {"0000010111", 16}, {"0000010110", 17},
    {"0000010101", 18}, {"0000010100", 19}, {"0000010011", 20}, {"0000010010", 21},
    {"00000100011", 22}, {"00000100010", 23}, {"00000100001", 24}, {"00000100000", 25},
    {"00000011111", 26}, {"00000011110", 27}, {"00000011101", 28}, {"00000011100", 29},
    {"00000011011", 30}, {"00000011010", 31}, {"00000011001", 32}, {"00000011000", 33},
    {"00000001111", 34}, {"00000001000", 35}, {nullptr, 0}};

enum { MB_QUANT = 1, MB_FWD = 2, MB_BWD = 4, MB_PATTERN = 8, MB_INTRA = 16 };
// B.2 macroblock_type for I, P and B pictures.
static const Code kMbTypeI[] = {{"1", MB_INTRA}, {"01", MB_QUANT | MB_INTRA}, {nullptr, 0}};
static const Code kMbTypeP[] = {
    {"1", MB_FWD | MB_PATTERN}, {"01", MB_PATTERN}, {"001", MB_FWD}, {"00011", MB_INTRA},
    {"00010", MB_QUANT | MB_FWD | MB_PATTERN}, {"00001", MB_QUANT | MB_PATTERN},
    {"000001", MB_QUANT | MB_INTRA}, {nullptr, 0}};
static const Code kMbTypeB[] = {
    {"10", MB_FWD | MB_BWD}, {"11", MB_FWD | MB_BWD | MB_PATTERN}, {"010", MB_BWD},
    {"011", MB_BWD | MB_PATTERN}, {"0010", MB_FWD}, {"0011", MB_FWD | MB_PATTERN},
    {"00011", MB_INTRA}, {"00010", MB_QUANT | MB_FWD | MB_BWD | MB_PATTERN},
    {"000011", MB_QUANT | MB_FWD | MB_PATTERN}, {"000010", MB_QUANT | MB_BWD | MB_PATTERN},
    {"000001", MB_QUANT | MB_INTRA}, {nullptr, 0}};

// B.3 coded_block_pattern.
static const Code kCbp[] = {
    {"111", 60}, {"1101", 4}, {"1100", 8}, {"1011", 16}, {"1010", 32}, {"10011", 12}, {"10010", 48},
    {"10001", 20}, {"10000", 40}, {"01111", 28}, {"01110", 44}, {"01101", 52}, {"01100", 56},
    {"01011", 1}, {"01010", 61}, {"01001", 2}, {"01000", 62}, {"001111", 24}, {"001110", 36},
    {"001101", 3}, {"001100", 63}, {"0010111", 5}, {"0010110", 9}, {"0010101", 17}, {"0010100", 33},
    {"0010011", 6}, {"0010010", 10}, {"0010001", 18}, {"0010000", 34}, {"00011111", 7},
    {"00011110", 11}, {"00011101", 19}, {"00011100", 35}, {"00011011", 13}, {"00011010", 49},
    {"00011001", 21}, {"00011000", 41}, {"00010111", 14}, {"00010110", 50}, {"00010101", 22},
    {"00010100", 42}, {"00010011", 15}, {"00010010", 51}, {"00010001", 23}, {"00010000", 43},
    {"00001111", 25}, {"00001110", 37}, {"00001101", 26}, {"00001100", 38}, {"00001011", 29},
    {"00001010", 45}, {"00001001", 53}, {"00001000", 57}, {"00000111", 30}, {"00000110", 46},
    {"00000101", 54}, {"00000100", 58}, {"000000111", 31}, {"000000110", 47}, {"000000101", 55},
    {"000000100", 59}, {"000000011", 27}, {"000000010", 39}, {nullptr, 0}};

// B.4 motion_code magnitude (sign bit follows for nonzero values).
static const Code kMotion[] = {
    {"1", 0}, {"01", 1}, {"001", 2}, {"0001", 3}, {"000011", 4}, {"0000101", 5}, {"0000100", 6},
    {"0000011", 7}, {"000001011", 8}, {"000001010", 9}, {"000001001", 10}, {"0000010001", 11},
    {"0000010000", 12}, {"0000001111", 13}, {"0000001110", 14}, {"0000001101", 15},
    {"0000001100", 16}, {nullptr, 0}};

// B.5 dct_dc_size_luminance / chrominance.
static const Code kDcLuma[] = {
    {"100", 0}, {"00", 1}, {"01", 2}, {"101", 3}, {"110", 4}, {"1110", 5}, {"11110", 6},
    {"111110", 7}, {"1111110", 8}, {nullptr, 0}};
static const Code kDcChroma[] = {
    {"00", 0}, {"01", 1}, {"10", 2}, {"110", 3}, {"1110", 4}, {"11110", 5}, {"111110", 6},
    {"1111110", 7}, {"11111110", 8}, {nullptr, 0}};

// B.5 dct_coeff_next: value = run << 8 | level. 0xFFFF end of block, 0xFFFE escape.
// The sign bit follows every run/level code. dct_coeff_first differs only in
// that "1s" means run 0 level 1 (decoded separately).
#define RL(r, l) ((r) << 8 | (l))
static const Code kDct[] = {
    {"10", 0xFFFF}, {"11", RL(0, 1)}, {"011", RL(1, 1)}, {"0100", RL(0, 2)}, {"0101", RL(2, 1)},
    {"00101", RL(0, 3)}, {"00111", RL(3, 1)}, {"00110", RL(4, 1)}, {"000110", RL(1, 2)},
    {"000111", RL(5, 1)}, {"000101", RL(6, 1)}, {"000100", RL(7, 1)}, {"0000110", RL(0, 4)},
    {"0000100", RL(2, 2)}, {"0000111", RL(8, 1)}, {"0000101", RL(9, 1)}, {"000001", 0xFFFE},
    {"00100110", RL(0, 5)}, {"00100001", RL(0, 6)}, {"00100101", RL(1, 3)}, {"00100100", RL(3, 2)},
    {"00100111", RL(10, 1)}, {"00100011", RL(11, 1)}, {"00100010", RL(12, 1)}, {"00100000", RL(13, 1)},
    {"0000001010", RL(0, 7)}, {"0000001100", RL(1, 4)}, {"0000001011", RL(2, 3)},
    {"0000001111", RL(4, 2)}, {"0000001001", RL(5, 2)}, {"0000001110", RL(14, 1)},
    {"0000001101", RL(15, 1)}, {"0000001000", RL(16, 1)}, {"000000011101", RL(0, 8)},
    {"000000011000", RL(0, 9)}, {"000000010011", RL(0, 10)}, {"000000010000", RL(0, 11)},
    {"000000011011", RL(1, 5)}, {"000000010100", RL(2, 4)}, {"000000011100", RL(3, 3)},
    {"000000010010", RL(4, 3)}, {"000000011110", RL(6, 2)}, {"000000010101", RL(7, 2)},
    {"000000010001", RL(8, 2)}, {"000000011111", RL(17, 1)}, {"000000011010", RL(18, 1)},
    {"000000011001", RL(19, 1)}, {"000000010111", RL(20, 1)}, {"000000010110", RL(21, 1)},
    {"0000000011010", RL(0, 12)}, {"0000000011001", RL(0, 13)}, {"0000000011000", RL(0, 14)},
    {"0000000010111", RL(0, 15)}, {"0000000010110", RL(1, 6)}, {"0000000010101", RL(1, 7)},
    {"0000000010100", RL(2, 5)}, {"0000000010011", RL(3, 4)}, {"0000000010010", RL(5, 3)},
    {"0000000010001", RL(9, 2)}, {"0000000010000", RL(10, 2)}, {"0000000011111", RL(22, 1)},
    {"0000000011110", RL(23, 1)}, {"0000000011101", RL(24, 1)}, {"0000000011100", RL(25, 1)},
    {"0000000011011", RL(26, 1)}, {"00000000011111", RL(0, 16)}, {"00000000011110", RL(0, 17)},
    {"00000000011101", RL(0, 18)}, {"00000000011100", RL(0, 19)}, {"00000000011011", RL(0, 20)},
    {"00000000011010", RL(0, 21)}, {"00000000011001", RL(0, 22)}, {"00000000011000", RL(0, 23)},
    {"00000000010111", RL(0, 24)}, {"00000000010110", RL(0, 25)}, {"00000000010101", RL(0, 26)},
    {"00000000010100", RL(0, 27)}, {"00000000010011", RL(0, 28)}, {"00000000010010", RL(0, 29)},
    {"00000000010001", RL(0, 30)}, {"00000000010000", RL(0, 31)}, {"000000000011000", RL(0, 32)},
    {"000000000010111", RL(0, 33)}, {"000000000010110", RL(0, 34)}, {"000000000010101", RL(0, 35)},
    {"000000000010100", RL(0, 36)}, {"000000000010011", RL(0, 37)}, {"000000000010010", RL(0, 38)},
    {"000000000010001", RL(0, 39)}, {"000000000010000", RL(0, 40)}, {"000000000011111", RL(1, 8)},
    {"000000000011110", RL(1, 9)}, {"000000000011101", RL(1, 10)}, {"000000000011100", RL(1, 11)},
    {"000000000011011", RL(1, 12)}, {"000000000011010", RL(1, 13)}, {"000000000011001", RL(1, 14)},
    {"0000000000010011", RL(1, 15)}, {"0000000000010010", RL(1, 16)}, {"0000000000010001", RL(1, 17)},
    {"0000000000010000", RL(1, 18)}, {"0000000000010100", RL(6, 3)}, {"0000000000011010", RL(11, 2)},
    {"0000000000011001", RL(12, 2)}, {"0000000000011000", RL(13, 2)}, {"0000000000010111", RL(14, 2)},
    {"0000000000010110", RL(15, 2)}, {"0000000000010101", RL(16, 2)}, {"0000000000011111", RL(27, 1)},
    {"0000000000011110", RL(28, 1)}, {"0000000000011101", RL(29, 1)}, {"0000000000011100", RL(30, 1)},
    {"0000000000011011", RL(31, 1)}, {nullptr, 0}};
#undef RL

// A lookup table built from a Code list: index the next 16 bits; entry = value
// and length. Codes are at most 16 bits; an unknown prefix has length 0.
struct Vlc {
    uint32_t value[1 << 16];
    uint8_t length[1 << 16];
    void build(const Code* codes)
    {
        std::memset(length, 0, sizeof length);
        for (const Code* c = codes; c->bits; ++c) {
            unsigned n = 0, bits = 0;
            for (const char* p = c->bits; *p; ++p) bits = bits << 1 | (*p == '1'), ++n;
            const unsigned first = bits << (16 - n), count = 1u << (16 - n);
            for (unsigned i = 0; i < count; ++i) { value[first + i] = (uint32_t)c->value; length[first + i] = (uint8_t)n; }
        }
    }
};

struct Tables {
    Vlc mbaInc, mbI, mbP, mbB, cbp, motion, dcLuma, dcChroma, dct;
    void build()
    {
        mbaInc.build(kMbaInc); mbI.build(kMbTypeI); mbP.build(kMbTypeP); mbB.build(kMbTypeB);
        cbp.build(kCbp); motion.build(kMotion); dcLuma.build(kDcLuma); dcChroma.build(kDcChroma); dct.build(kDct);
    }
};

// Bit reader over guest memory: the slice's bytes up to the end of the
// bitstream ring (first segment), then from the ring's start (second segment,
// empty when the slice does not reach the end). Bytes past both read as zero,
// and overrun() reports reading past them.
template<class Mem> struct Bits {
    const Mem* mem;
    uint32_t ea, n1, ea2, end;  // segments [ea, ea + n1) and [ea2, ea2 + end - n1)
    uint64_t cache; int have;   // left-aligned bits
    uint32_t consumed;          // bytes loaded into the cache
    void start(const Mem* m, uint32_t first, uint32_t avail, uint32_t second, uint32_t avail2)
    {
        mem = m; ea = first; n1 = avail; ea2 = second; end = avail + avail2 < avail ? avail : avail + avail2;
        cache = 0; have = 0; consumed = 0; fill();
    }
    bool overrun() const { return (uint64_t)consumed * 8 - (uint64_t)have > (uint64_t)end * 8; }
    void fill()
    {
        while (have <= 56) {
            const uint8_t b = consumed < n1 ? mem->r8(ea + consumed) : consumed < end ? mem->r8(ea2 + (consumed - n1)) : 0;
            ++consumed;
            cache |= (uint64_t)b << (56 - have);
            have += 8;
        }
    }
    uint32_t peek(int n) const { return (uint32_t)(cache >> (64 - n)); }
    void skip(int n) { cache <<= n; have -= n; fill(); }
    uint32_t get(int n) { uint32_t v = peek(n); skip(n); return v; }
    int vlc(const Vlc& t)
    {
        const uint32_t i = peek(16);
        const int n = t.length[i];
        if (!n) return -1;
        skip(n);
        return (int)t.value[i];
    }
    bool atStartCode() const { return peek(23) == 0; }
};

struct Picture {
    int type = 0;  // 1 I, 2 P, 3 B
    int fullPelFwd = 0, fwdRSize = 0, fullPelBwd = 0, bwdRSize = 0;
};

struct Frame { uint32_t y, u, v; };

struct Stats { unsigned slices = 0, macroblocks = 0, errors = 0; };

// IDCT: 8x8 in place, natural order input (dequantized), output samples
// (intra: final pixel values before clamp; non-intra: residual).
// Separable integer transform (Chen-Wang factorization), accurate to IEEE
// 1180 limits. Rows keep 3 extra fraction bits for the columns.
inline void idct_int(int32_t* b)
{
    enum { W1 = 2841, W2 = 2676, W3 = 2408, W5 = 1609, W6 = 1108, W7 = 565 };
    for (int r = 0; r < 8; ++r) {
        int32_t* p = b + r * 8;
        int32_t x1 = p[4] * 2048, x2 = p[6], x3 = p[2], x4 = p[1], x5 = p[7], x6 = p[5], x7 = p[3];
        if (!(x1 | x2 | x3 | x4 | x5 | x6 | x7)) {
            const int32_t dc = p[0] * 8;
            for (int i = 0; i < 8; ++i) p[i] = dc;
            continue;
        }
        int32_t x0 = p[0] * 2048 + 128, x8;
        x8 = W7 * (x4 + x5); x4 = x8 + (W1 - W7) * x4; x5 = x8 - (W1 + W7) * x5;
        x8 = W3 * (x6 + x7); x6 = x8 - (W3 - W5) * x6; x7 = x8 - (W3 + W5) * x7;
        x8 = x0 + x1; x0 -= x1;
        x1 = W6 * (x3 + x2); x2 = x1 - (W2 + W6) * x2; x3 = x1 + (W2 - W6) * x3;
        x1 = x4 + x6; x4 -= x6; x6 = x5 + x7; x5 -= x7;
        x7 = x8 + x3; x8 -= x3; x3 = x0 + x2; x0 -= x2;
        x2 = (181 * (x4 + x5) + 128) >> 8; x4 = (181 * (x4 - x5) + 128) >> 8;
        p[0] = (x7 + x1) >> 8; p[1] = (x3 + x2) >> 8; p[2] = (x0 + x4) >> 8; p[3] = (x8 + x6) >> 8;
        p[4] = (x8 - x6) >> 8; p[5] = (x0 - x4) >> 8; p[6] = (x3 - x2) >> 8; p[7] = (x7 - x1) >> 8;
    }
    for (int c = 0; c < 8; ++c) {
        int32_t* p = b + c;
        int32_t x1 = p[32] * 256, x2 = p[48], x3 = p[16], x4 = p[8], x5 = p[56], x6 = p[40], x7 = p[24];
        if (!(x1 | x2 | x3 | x4 | x5 | x6 | x7)) {
            const int32_t v = (p[0] + 32) >> 6;
            for (int i = 0; i < 8; ++i) p[i * 8] = v;
            continue;
        }
        int32_t x0 = p[0] * 256 + 8192, x8;
        x8 = W7 * (x4 + x5) + 4; x4 = (x8 + (W1 - W7) * x4) >> 3; x5 = (x8 - (W1 + W7) * x5) >> 3;
        x8 = W3 * (x6 + x7) + 4; x6 = (x8 - (W3 - W5) * x6) >> 3; x7 = (x8 - (W3 + W5) * x7) >> 3;
        x8 = x0 + x1; x0 -= x1;
        x1 = W6 * (x3 + x2) + 4; x2 = (x1 - (W2 + W6) * x2) >> 3; x3 = (x1 + (W2 - W6) * x3) >> 3;
        x1 = x4 + x6; x4 -= x6; x6 = x5 + x7; x5 -= x7;
        x7 = x8 + x3; x8 -= x3; x3 = x0 + x2; x0 -= x2;
        x2 = (181 * (x4 + x5) + 128) >> 8; x4 = (181 * (x4 - x5) + 128) >> 8;
        p[0] = (x7 + x1) >> 14; p[8] = (x3 + x2) >> 14; p[16] = (x0 + x4) >> 14; p[24] = (x8 + x6) >> 14;
        p[32] = (x8 - x6) >> 14; p[40] = (x0 - x4) >> 14; p[48] = (x3 - x2) >> 14; p[56] = (x7 - x1) >> 14;
    }
}

using Idct = void (*)(int32_t* block);

template<class Mem> struct Decoder {
    const Tables* tab;
    Mem* mem;
    Idct idct = idct_int;
    uint8_t intraQ[64], nonIntraQ[64];  // natural order
    int width = 640, height = 368, mbWidth = 40, mbHeight = 23;
    int lumaPitch = 640, chromaPitch = 384, lumaRows = 384;  // frame buffer geometry (set by the adapter)
    Picture pic;
    Frame fwd{}, bwd{}, out{};
    Stats stats;
    int fail = 0, failMb = 0;

    // Sequence header at h (pointing at 00 00 01 B3, at least 140 bytes).
    bool sequence(const uint8_t* h)
    {
        if (be32(h) != 0x000001B3u) return false;
        width = (h[4] << 4) | (h[5] >> 4); height = ((h[5] & 15) << 8) | h[6];
        mbWidth = (width + 15) / 16; mbHeight = (height + 15) / 16;
        // From byte 8: bit_rate(18) marker(1) vbv_buffer_size(10)
        // constrained(1) load_intra(1) [64 x 8] load_non_intra(1) [64 x 8].
        const uint8_t* q = h + 8; int bitpos = 0;
        auto get = [&](int n) {
            uint32_t v = 0;
            for (int i = 0; i < n; ++i) {
                const int byte = bitpos >> 3, bit = 7 - (bitpos & 7);
                v = v << 1 | ((q[byte] >> bit) & 1); ++bitpos;
            }
            return v;
        };
        get(18); get(1); get(10); get(1);
        if (get(1)) { for (int i = 0; i < 64; ++i) intraQ[kZigzag[i]] = (uint8_t)get(8); }
        else std::memcpy(intraQ, kDefaultIntra, 64);
        if (get(1)) { for (int i = 0; i < 64; ++i) nonIntraQ[kZigzag[i]] = (uint8_t)get(8); }
        else std::memset(nonIntraQ, 16, 64);
        return true;
    }

    // Picture header at h (pointing at 00 00 01 00).
    bool pictureHeader(const uint8_t* h)
    {
        if (be32(h) != 0x00000100u) return false;
        int bitpos = 0; const uint8_t* q = h + 4;
        auto get = [&](int n) {
            uint32_t v = 0;
            for (int i = 0; i < n; ++i) {
                const int byte = bitpos >> 3, bit = 7 - (bitpos & 7);
                v = v << 1 | ((q[byte] >> bit) & 1); ++bitpos;
            }
            return v;
        };
        get(10);
        pic.type = (int)get(3);
        get(16);
        pic.fullPelFwd = pic.fwdRSize = pic.fullPelBwd = pic.bwdRSize = 0;
        if (pic.type == 2 || pic.type == 3) { pic.fullPelFwd = (int)get(1); pic.fwdRSize = (int)get(3) - 1; }
        if (pic.type == 3) { pic.fullPelBwd = (int)get(1); pic.bwdRSize = (int)get(3) - 1; }
        return pic.type >= 1 && pic.type <= 3 && pic.fwdRSize >= 0 && pic.bwdRSize >= 0;
    }

    // ---- per-slice state ----
    Bits<Mem> bits;
    int qscale = 1;
    int dcPred[3];
    int prevFwd[2], prevBwd[2];  // motion vector predictors (recon units)
    int lastType = 0;
    int mbRow = 0, mbAddr = 0;
    int curFwd[2], curBwd[2];

    void resetDc() { dcPred[0] = dcPred[1] = dcPred[2] = 1024; }

    int motionComponent(int rSize, int prev, int& recon)
    {
        const int code = bits.vlc(tab->motion);
        if (code < 0) return -1;
        int delta = 0;
        if (code != 0) {
            const int sign = (int)bits.get(1);
            const int f = 1 << rSize;
            int r = 0;
            if (rSize) r = (int)bits.get(rSize);
            delta = ((code - 1) * f) + r + 1;
            if (sign) delta = -delta;
        }
        const int f = 1 << rSize;
        int v = prev + delta;
        const int high = 16 * f - 1, low = -16 * f, range = 32 * f;
        if (v > high) v -= range;
        else if (v < low) v += range;
        recon = v;
        return 0;
    }

    // Prediction of one block (bw x bh) from a reference plane at half-pel MV.
    // A valid stream keeps vectors inside the picture; a corrupt one is
    // clamped so reads never leave the reference plane (pitch x rows).
    void predict(uint8_t* dst, int dstPitch, uint32_t ref, int pitch, int rows, int x, int y, int mvx, int mvy, int bw, int bh)
    {
        int ix = x + (mvx >> 1), iy = y + (mvy >> 1);
        const int hx = mvx & 1, hy = mvy & 1;
        if (ix < 0) ix = 0;
        if (ix > pitch - bw - hx) ix = pitch - bw - hx;
        if (iy < 0) iy = 0;
        if (iy > rows - bh - hy) iy = rows - bh - hy;
        for (int j = 0; j < bh; ++j)
            for (int i = 0; i < bw; ++i) {
                const uint32_t p = ref + (uint32_t)((iy + j) * pitch + ix + i);
                int a = mem->r8(p);
                if (hx && hy) a = (a + mem->r8(p + 1) + mem->r8(p + pitch) + mem->r8(p + pitch + 1) + 2) >> 2;
                else if (hx) a = (a + mem->r8(p + 1) + 1) >> 1;
                else if (hy) a = (a + mem->r8(p + pitch) + 1) >> 1;
                dst[j * dstPitch + i] = (uint8_t)a;
            }
    }

    static int sat(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

    bool block(int index, bool intra, int32_t* coef)
    {
        std::memset(coef, 0, 64 * sizeof(int32_t));
        int i = 0;
        if (intra) {
            const int c = index < 4 ? 0 : index - 3;
            const int size = bits.vlc(c == 0 ? tab->dcLuma : tab->dcChroma);
            if (size < 0) { fail = __LINE__; failMb = mbAddr; return false; }
            int diff = 0;
            if (size) {
                const int v = (int)bits.get(size);
                diff = (v & (1 << (size - 1))) ? v : v + 1 - (1 << size);
            }
            dcPred[c] += diff * 8;
            coef[0] = dcPred[c];
            i = 1;
        } else {
            // dct_coeff_first: "1s" = run 0, level 1
            if (bits.peek(1)) {
                bits.skip(1);
                const int lvl = bits.get(1) ? -1 : 1;
                coef[kZigzag[0]] = dequant(lvl, 0, false);
                i = 1;
            }
        }
        for (;;) {
            const int rl = bits.vlc(tab->dct);
            if (rl < 0) { fail = __LINE__; failMb = mbAddr; return false; }
            if (rl == 0xFFFF) break;
            int run, level;
            if (rl == 0xFFFE) {
                run = (int)bits.get(6);
                int l = (int)bits.get(8);
                if (l == 0) l = (int)bits.get(8);
                else if (l == 128) l = (int)bits.get(8) - 256;
                else if (l > 128) l -= 256;
                level = l;
            } else {
                run = rl >> 8; level = rl & 0xFF;
                if (bits.get(1)) level = -level;
            }
            i += run;
            if (i > 63) { fail = __LINE__; failMb = mbAddr; return false; }
            coef[kZigzag[i]] = dequant(level, kZigzag[i], intra);
            ++i;
        }
        return true;
    }

    int dequant(int level, int pos, bool intra)
    {
        if (!level) return 0;
        int v;
        if (intra) v = (2 * level * qscale * intraQ[pos]) / 16;
        else v = ((2 * level + (level > 0 ? 1 : -1)) * qscale * nonIntraQ[pos]) / 16;
        if ((v & 1) == 0) v -= v > 0 ? 1 : (v < 0 ? -1 : 0);
        if (v > 2047) v = 2047;
        if (v < -2048) v = -2048;
        return v;
    }

    // Reconstruct one macroblock at (mbx, mby).
    void macroblock(int mbx, int mby, int type, int cbp, bool decodeBlocks)
    {
        uint8_t pred[6][64];
        int32_t coef[64];
        const bool intra = type & MB_INTRA;
        // Prediction
        if (!intra) {
            uint8_t a[384], b[384];
            const int x = mbx * 16, y = mby * 16;
            auto build = [&](uint8_t* dst, const Frame& f, const int* mv) {
                predict(dst, 16, f.y, lumaPitch, lumaRows, x, y, mv[0], mv[1], 16, 16);
                const int cx = mv[0] / 2, cy = mv[1] / 2;  // truncation toward zero (11172-2)
                predict(dst + 256, 8, f.u, chromaPitch, lumaRows / 2, x / 2, y / 2, cx, cy, 8, 8);
                predict(dst + 320, 8, f.v, chromaPitch, lumaRows / 2, x / 2, y / 2, cx, cy, 8, 8);
            };
            const bool useF = type & MB_FWD, useB = type & MB_BWD;
            const int zero[2] = {0, 0};
            if (useF || (!useF && !useB)) build(a, fwd, useF ? curFwd : zero);
            if (useB) build(b, bwd, curBwd);
            uint8_t* p = useB && !useF ? b : a;
            if (useF && useB) for (int k = 0; k < 384; ++k) a[k] = (uint8_t)((a[k] + b[k] + 1) >> 1);
            for (int blk = 0; blk < 4; ++blk)
                for (int j = 0; j < 8; ++j)
                    std::memcpy(&pred[blk][j * 8], p + ((blk >> 1) * 8 + j) * 16 + (blk & 1) * 8, 8);
            std::memcpy(pred[4], p + 256, 64);
            std::memcpy(pred[5], p + 320, 64);
        }
        uint8_t outBlk[6][64];
        for (int blk = 0; blk < 6; ++blk) {
            const bool coded = intra || (cbp & (32 >> blk));
            if (coded && decodeBlocks) {
                if (!block(blk, intra, coef)) { ++stats.errors; std::memset(coef, 0, sizeof coef); }
                idct(coef);
                for (int k = 0; k < 64; ++k) outBlk[blk][k] = (uint8_t)sat(intra ? coef[k] : pred[blk][k] + coef[k]);
            } else {
                std::memcpy(outBlk[blk], pred[blk], 64);
            }
        }
        // Write
        const uint32_t x = (uint32_t)mbx * 16, y = (uint32_t)mby * 16;
        for (int j = 0; j < 16; ++j) {
            uint8_t row[16];
            std::memcpy(row, &outBlk[(j >> 3) * 2][(j & 7) * 8], 8);
            std::memcpy(row + 8, &outBlk[(j >> 3) * 2 + 1][(j & 7) * 8], 8);
            mem->w(out.y + (y + j) * lumaPitch + x, row, 16);
        }
        for (int j = 0; j < 8; ++j) {
            mem->w(out.u + (y / 2 + j) * chromaPitch + x / 2, &outBlk[4][j * 8], 8);
            mem->w(out.v + (y / 2 + j) * chromaPitch + x / 2, &outBlk[5][j * 8], 8);
        }
        ++stats.macroblocks;
    }

    // Decode one slice starting at its slice start code: `avail` bytes from
    // `ea`, then `avail2` bytes from `ea2` (where the bitstream ring wraps).
    bool slice(uint32_t ea, uint32_t avail, uint32_t ea2 = 0, uint32_t avail2 = 0)
    {
        bits.start(mem, ea, avail, ea2, avail2);
        const uint32_t code = bits.get(32);
        if ((code >> 8) != 1 || (code & 0xFF) < 1 || (int)(code & 0xFF) > mbHeight) { fail = __LINE__; failMb = mbAddr; return false; }
        mbRow = (int)(code & 0xFF) - 1;
        const int mbCount = mbWidth * mbHeight;
        qscale = (int)bits.get(5);
        while (bits.get(1)) bits.get(8);
        resetDc();
        prevFwd[0] = prevFwd[1] = prevBwd[0] = prevBwd[1] = 0;
        curFwd[0] = curFwd[1] = curBwd[0] = curBwd[1] = 0;
        mbAddr = mbRow * mbWidth - 1;
        lastType = 0;
        bool first = true;
        while (!bits.atStartCode() && !bits.overrun()) {
            int inc = 0;
            for (;;) {
                const int v = bits.vlc(tab->mbaInc);
                if (v < 0) { fail = __LINE__; failMb = mbAddr; return false; }
                if (v == 34) continue;
                if (v == 35) { inc += 33; continue; }
                inc += v; break;
            }
            if (mbAddr + inc >= mbCount) { fail = __LINE__; failMb = mbAddr; return false; }
            // Skipped macroblocks (not before the first one of a slice).
            if (!first && inc > 1) {
                for (int s = 1; s < inc; ++s) {
                    const int a = mbAddr + s;
                    if (pic.type == 2) {
                        curFwd[0] = curFwd[1] = 0; prevFwd[0] = prevFwd[1] = 0;
                        macroblock(a % mbWidth, a / mbWidth, MB_FWD, 0, false);
                    } else if (pic.type == 3) {
                        macroblock(a % mbWidth, a / mbWidth, lastType & (MB_FWD | MB_BWD), 0, false);
                    }
                }
                resetDc();
            }
            mbAddr += inc;
            first = false;
            const Vlc& tt = pic.type == 1 ? tab->mbI : pic.type == 2 ? tab->mbP : tab->mbB;
            int type = bits.vlc(tt);
            if (type < 0) { fail = __LINE__; failMb = mbAddr; return false; }
            if (type & MB_QUANT) qscale = (int)bits.get(5);
            if (type & MB_INTRA) {
                prevFwd[0] = prevFwd[1] = prevBwd[0] = prevBwd[1] = 0;
            } else {
                resetDc();
                if (type & MB_FWD) {
                    int rx, ry;
                    if (motionComponent(pic.fwdRSize, prevFwd[0], rx) || motionComponent(pic.fwdRSize, prevFwd[1], ry)) { fail = __LINE__; failMb = mbAddr; return false; }
                    prevFwd[0] = rx; prevFwd[1] = ry;
                    curFwd[0] = pic.fullPelFwd ? rx << 1 : rx; curFwd[1] = pic.fullPelFwd ? ry << 1 : ry;
                } else if (pic.type == 2) {
                    prevFwd[0] = prevFwd[1] = 0; curFwd[0] = curFwd[1] = 0;
                }
                if (type & MB_BWD) {
                    int rx, ry;
                    if (motionComponent(pic.bwdRSize, prevBwd[0], rx) || motionComponent(pic.bwdRSize, prevBwd[1], ry)) { fail = __LINE__; failMb = mbAddr; return false; }
                    prevBwd[0] = rx; prevBwd[1] = ry;
                    curBwd[0] = pic.fullPelBwd ? rx << 1 : rx; curBwd[1] = pic.fullPelBwd ? ry << 1 : ry;
                }
            }
            int cbp = 0;
            if (type & MB_PATTERN) {
                cbp = bits.vlc(tab->cbp);
                if (cbp < 0) { fail = __LINE__; failMb = mbAddr; return false; }
            }
            // P macroblocks without forward motion predict from the zero vector.
            int mcType = type;
            if (pic.type == 2 && !(type & MB_INTRA)) mcType |= MB_FWD;
            macroblock(mbAddr % mbWidth, mbAddr / mbWidth, mcType, cbp, true);
            lastType = type;
        }
        ++stats.slices;
        if (bits.overrun()) { fail = __LINE__; failMb = mbAddr; return false; }
        return true;
    }

    uint32_t rd32(uint32_t ea) const
    {
        return (uint32_t)mem->r8(ea) << 24 | (uint32_t)mem->r8(ea + 1) << 16 | (uint32_t)mem->r8(ea + 2) << 8 | mem->r8(ea + 3);
    }

    // The task's picture command (80 bytes, big-endian words):
    //   0 command (2 = decode one picture)   1 work area
    //   2..5 forward reference {U, V, Y, rows << 16 | luma pitch}
    //   6..9 backward reference (same form)  14 output Y (same layout)
    // Work area: +0x80 slice claim counter (atomic), +0x100 slice count,
    // +0x280 + 0x80 * i slice descriptor {offset, slice EA, bytes to the ring end,
    //   ring start, bytes from the ring start} (the last 0 when nothing wraps),
    // +0x4D80 stream headers, two sections of 512 bytes:
    //   [0, 512)    sequence header, GOP and the GOP's first (I) picture header
    //   [512, 1024) the latest other picture header
    //   word at +1028 nonzero when the current picture is the second section's.
    // (The bitstream ring before slice 0 is not reliable: a slice after the
    // ring wrap is presented through a mirror, without what preceded it.)
    // Reads only; nothing is claimed or written. False = not supported here.
    uint32_t workArea = 0, sliceCount = 0;
    int refused = 0;  // source line of the check that declined the command
    bool pictureFromHeaders(const uint8_t* h, int from, int to)
    {
        for (int i = from; i + 12 <= to; ++i)
            if (be32(h + i) == 0x100u) return pictureHeader(h + i);
        return false;
    }
    bool prepare(uint32_t commandEa)
    {
        uint32_t cmd[16];
        for (int i = 0; i < 16; ++i) cmd[i] = rd32(commandEa + i * 4);
        if (cmd[0] != 2) { refused = __LINE__; return false; }
        workArea = cmd[1];
        sliceCount = rd32(workArea + 0x100);
        const uint32_t geometry = cmd[5] ? cmd[5] : cmd[9];
        const uint32_t refY = cmd[5] ? cmd[4] : cmd[8], refU = cmd[5] ? cmd[2] : cmd[6], refV = cmd[5] ? cmd[3] : cmd[7];
        lumaPitch = (int)(geometry & 0xFFFF); lumaRows = (int)(geometry >> 16);
        if (refU - refY != (uint32_t)(lumaPitch * lumaRows) || lumaRows < 32 || (lumaRows & 15) || (lumaPitch & 15)) { refused = __LINE__; return false; }
        chromaPitch = (int)((refV - refU) / (uint32_t)(lumaRows / 2));
        if ((refV - refU) % (uint32_t)(lumaRows / 2) || chromaPitch < lumaPitch / 2) { refused = __LINE__; return false; }
        fwd = {cmd[4], cmd[2], cmd[3]};
        bwd = {cmd[8], cmd[6], cmd[7]};
        out = {cmd[14], cmd[14] + (refU - refY), cmd[14] + (refV - refY)};
        uint8_t h[1032];
        for (int i = 0; i < (int)sizeof h; ++i) h[i] = mem->r8(workArea + 0x4D80 + i);
        int s = 0;
        while (s + 140 <= 512 && be32(h + s) != 0x1B3u) ++s;
        if (s + 140 > 512 || !sequence(h + s)) { refused = __LINE__; return false; }
        if (mbWidth * 16 > lumaPitch || mbHeight * 16 > lumaRows || mbWidth * 8 > chromaPitch) { refused = __LINE__; return false; }
        if (!sliceCount || sliceCount > 1024) { refused = __LINE__; return false; }
        const bool second = be32(h + 1028) != 0;
        if (!(second ? pictureFromHeaders(h, 512, 1024) : pictureFromHeaders(h, s + 12, 512))) { refused = __LINE__; return false; }
        return true;
    }
    struct SliceData { uint32_t ea, avail, ea2, avail2; };
    SliceData sliceDescriptor(uint32_t index) const
    {
        const uint32_t d = workArea + 0x280 + index * 0x80;
        return {rd32(d + 4), rd32(d + 8), rd32(d + 12), rd32(d + 16)};
    }
};

}  // namespace cri_mpv
