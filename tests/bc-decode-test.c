/* Software BC1-3 decoding for Vulkan devices without BC textures. */
#undef NDEBUG
#include "../port/bc_decode.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    uint32_t out[16];
    /* Red/blue endpoints, c0 > c1: indices 0,1,2,3 on the first row. */
    const uint8_t opaque[8] = { 0x00,0xF8, 0x1F,0x00, 0xE4,0,0,0 };
    bc_decode_block(1, opaque, out);
    assert(out[0] == 0xFF0000FFu && out[1] == 0xFFFF0000u);
    assert(out[2] == 0xFF5500AAu && out[3] == 0xFFAA0055u && out[4] == out[0]);
    /* c0 <= c1: the midpoint and transparent black, in BC1 only. */
    const uint8_t punch[8] = { 0x1F,0x00, 0x00,0xF8, 0xE4,0,0,0 };
    bc_decode_block(1, punch, out);
    assert(out[2] == 0xFF7F007Fu && out[3] == 0u);
    uint8_t wide[16] = { 0x10,0x32 };
    memcpy(wide + 8, punch, 8);
    bc_decode_block(2, wide, out);
    assert(out[0] >> 24 == 0 && out[1] >> 24 == 17 && out[2] >> 24 == 34 && out[3] >> 24 == 51);
    assert((out[3] & 0xFFFFFFu) == 0x5500AAu); /* never the 3-colour mode */
    /* BC3 alpha: indices 0..3, eight-value then six-value mode. */
    uint8_t alpha[16] = { 255,0, 0x88,0x06,0,0,0,0 };
    memcpy(alpha + 8, opaque, 8);
    bc_decode_block(3, alpha, out);
    assert(out[0] >> 24 == 255 && out[1] >> 24 == 0 && out[2] >> 24 == 218 && out[3] >> 24 == 182);
    alpha[0] = 0; alpha[1] = 255; alpha[2] = 0x3E; alpha[3] = 0; /* indices 6,7,0,0 */
    bc_decode_block(3, alpha, out);
    assert(out[0] >> 24 == 0 && out[1] >> 24 == 255 && out[2] >> 24 == 0);
    /* Small mips: a 2x1 level still reads one block and writes only its texels. */
    uint32_t small[3] = { 0, 0, 0x12345678u };
    bc_decode_image(1, opaque, 8, 1, 2, 1, small);
    assert(small[0] == 0xFF0000FFu && small[1] == 0xFFFF0000u && small[2] == 0x12345678u);
    /* Missing source rows stay transparent instead of reading past the data. */
    uint32_t tall[32];
    bc_decode_image(1, opaque, 8, 1, 4, 8, tall);
    assert(tall[0] == 0xFF0000FFu && tall[16] == 0 && tall[31] == 0);
    puts("PASS BC1-3 software decode");
    return 0;
}
