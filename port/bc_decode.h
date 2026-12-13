/* BC1-3 (DXT1/3/5) to RGBA8, for Vulkan devices without textureCompressionBC
 * (most Mali GPUs). PS3 titles ship nearly all textures in these formats. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static inline uint32_t bc_rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a)
{
    return r | g << 8 | b << 16 | a << 24; /* bytes R,G,B,A (little-endian host) */
}

/* The 8-byte colour block into 4x4 RGBA8 texels. Only BC1 has the 3-colour mode. */
static inline void bc_color_block(const uint8_t* src, uint32_t out[16], int bc1)
{
    const uint32_t c0 = src[0] | (uint32_t)src[1] << 8, c1 = src[2] | (uint32_t)src[3] << 8;
    uint32_t bits = src[4] | (uint32_t)src[5] << 8 | (uint32_t)src[6] << 16 | (uint32_t)src[7] << 24;
    uint32_t c[2][3], palette[4];
    const uint32_t raw[2] = { c0, c1 };
    for (int i = 0; i < 2; i++) {
        const uint32_t r = raw[i] >> 11, g = raw[i] >> 5 & 63u, b = raw[i] & 31u;
        c[i][0] = r << 3 | r >> 2; c[i][1] = g << 2 | g >> 4; c[i][2] = b << 3 | b >> 2;
    }
    palette[0] = bc_rgba(c[0][0], c[0][1], c[0][2], 255);
    palette[1] = bc_rgba(c[1][0], c[1][1], c[1][2], 255);
    if (!bc1 || c0 > c1) {
        palette[2] = bc_rgba((2*c[0][0]+c[1][0])/3, (2*c[0][1]+c[1][1])/3, (2*c[0][2]+c[1][2])/3, 255);
        palette[3] = bc_rgba((c[0][0]+2*c[1][0])/3, (c[0][1]+2*c[1][1])/3, (c[0][2]+2*c[1][2])/3, 255);
    } else {
        palette[2] = bc_rgba((c[0][0]+c[1][0])/2, (c[0][1]+c[1][1])/2, (c[0][2]+c[1][2])/2, 255);
        palette[3] = 0;
    }
    for (int i = 0; i < 16; i++, bits >>= 2) out[i] = palette[bits & 3u];
}

/* kind: 1, 2 or 3 for BC1/2/3. */
static inline void bc_decode_block(int kind, const uint8_t* src, uint32_t out[16])
{
    if (kind == 1) { bc_color_block(src, out, 1); return; }
    bc_color_block(src + 8, out, 0);
    if (kind == 2) {
        for (int i = 0; i < 16; i++) {
            const uint32_t a = src[i >> 1] >> (i & 1 ? 4 : 0) & 15u;
            out[i] = (out[i] & 0xFFFFFFu) | (a * 17u) << 24;
        }
        return;
    }
    uint32_t alpha[8];
    uint64_t bits = 0;
    alpha[0] = src[0]; alpha[1] = src[1];
    if (alpha[0] > alpha[1]) {
        for (uint32_t i = 1; i < 7; i++) alpha[i+1] = ((7-i)*alpha[0] + i*alpha[1]) / 7;
    } else {
        for (uint32_t i = 1; i < 5; i++) alpha[i+1] = ((5-i)*alpha[0] + i*alpha[1]) / 5;
        alpha[6] = 0; alpha[7] = 255;
    }
    for (int i = 0; i < 6; i++) bits |= (uint64_t)src[2+i] << (8*i);
    for (int i = 0; i < 16; i++, bits >>= 3)
        out[i] = (out[i] & 0xFFFFFFu) | alpha[bits & 7u] << 24;
}

/* One w x h texel image; `rows` block rows of `row_bytes` each are readable.
 * Texels the source does not cover become transparent black. */
static inline void bc_decode_image(int kind, const uint8_t* src, size_t row_bytes, uint32_t rows,
                                   uint32_t w, uint32_t h, uint32_t* out)
{
    const size_t block = kind == 1 ? 8u : 16u;
    for (uint32_t y = 0; y < h; y += 4) {
        const uint32_t ny = h - y < 4u ? h - y : 4u;
        const uint8_t* row = src + (size_t)(y / 4u) * row_bytes;
        for (uint32_t x = 0; x < w; x += 4) {
            const uint32_t nx = w - x < 4u ? w - x : 4u;
            uint32_t texels[16];
            if (y / 4u < rows && (size_t)(x / 4u + 1u) * block <= row_bytes)
                bc_decode_block(kind, row + (size_t)(x / 4u) * block, texels);
            else
                memset(texels, 0, sizeof texels);
            for (uint32_t j = 0; j < ny; j++)
                memcpy(out + (size_t)(y + j) * w + x, texels + 4u * j, nx * 4u);
        }
    }
}
