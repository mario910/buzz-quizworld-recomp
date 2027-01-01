#include "ready.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static _Alignas(8) uint8_t memory[0x12000];

int main(void) {
#ifdef TV_BRAIN_COMPLETION
    const uint32_t sites[] = {0x3bf1c, 0x3c04c, 0x3c570, 0x5f4a4, 0x5197c};
    const unsigned wide = 3;
    assert(!tv_completion(0x3c24c,1,0x10004,0x10000,0).width);
#else
    const uint32_t sites[] = {0x3c11c, 0x3c24c, 0x3c770, 0x76118, 0x5eff0, 0x50ae0};
    const unsigned wide = 4;
    assert(!tv_completion(0x3c04c,1,0x10004,0x10000,0).width);
#endif
    for (unsigned i = 0; i < sizeof sites / sizeof sites[0]; ++i) {
        const uint32_t lr = sites[i];
        const uint32_t ea = i < 3 ? 0x11020 : i < wide ? 0x110a0 : 0x10004;
        const uint32_t width = i < wide ? 8 : 4;
        TvCompletion c = tv_completion(lr, 0x11223344, 0x10004, 0x10000, sizeof memory);
        assert(c.ea == ea && c.width == width);
        memset(memory, 0, sizeof memory);
        assert(!tv_completion_ready(memory, c));
        if (width == 8) memory[ea + 7] = 1;
        else memcpy(memory + ea, "\x11\x22\x33\x44", 4);
        assert(tv_completion_ready(memory, c));
        assert(!tv_completion(lr, 1, 0x10005, 0x10001, 0).width);
        assert(!tv_completion(lr, 1, 0x10004, 0x10000, ea+width-1).width);
        assert(!tv_completion(lr, 1, 0, 0, 0).width);
        assert(!tv_completion(lr, 1, 0xe0000000, 0xfffffff8, 0).width);
    }
    assert(!tv_completion(0, 1, 0x10004, 0x10000, 0).width);
    puts("Completion predicates passed");
}
