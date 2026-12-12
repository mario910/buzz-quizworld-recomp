/* Update 1.02 mixer loop join (generate-audio-compressor.py --update-102).
 * The 1.02 lift splits the EU 0x4F24 loop over two functions. The generator
 * joins them; this checks the original pieces, chained through their own
 * trampoline, against the joined lift and the native leaf on complete
 * states: every GPR, all of LS, the exit PC and the next trampoline target. */
#define _GNU_SOURCE
#include "spu_context.h"
#ifdef BUZZ_AUDIO_TEST_X86_RTZ
#include <immintrin.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

SPU_THREAD_LOCAL void (*g_spu_trampoline_fn)(spu_context*);
void spu_indirect_branch(spu_context* ctx) { (void)ctx; abort(); }
void buzz_audio_00004F24_split(spu_context*);
void buzz_audio_00004F24_oracle(spu_context*);
void buzz_audio_00004F24_local(spu_context*);

static spu_context seed, split, joined, local;
static unsigned rng = 0x4f24u;
static const unsigned boundaries[] = {0, 0x80000000u, 0x00000001u, 0x007fffffu,
    0x00800000u, 0x3f800000u, 0xbf800000u, 0x7f7fffffu, 0x7f800000u, 0xffffffffu};
static unsigned word(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

static void run(spu_context* to, void (*fn)(spu_context*), void** next)
{
    memcpy(to, &seed, sizeof *to);
    to->ls = to->ls_store;
    memcpy(to->ls, seed.ls, SPU_LS_SIZE);
    g_spu_trampoline_fn = NULL;
    fn(to);
    *next = (void*)g_spu_trampoline_fn;
}

static int same(const spu_context* a, void* next_a, spu_context* b, void* next_b)
{
    if (next_a != next_b || !next_a || memcmp(a->ls, b->ls, SPU_LS_SIZE)) return 0;
    unsigned char* const ls = b->ls;
    b->ls = a->ls;
    const int equal = !memcmp(a, b, sizeof *a);
    b->ls = ls;
    return equal;
}

int main(void)
{
    alarm(40); /* A malformed join cannot hang the test. */
    unsigned exits[2] = {0, 0};
    void* first_exit = NULL;
    for (unsigned n = 0; n < 4000; ++n) {
        memset(&seed, 0, sizeof seed);
        seed.ls = seed.ls_store;
        for (unsigned r = 0; r < 128; ++r) for (unsigned lane = 0; lane < 4; ++lane)
            seed.gpr[r]._u32[lane] = n % 8 == 0 ? boundaries[(r + lane + n / 8) % 10] : word();
        for (unsigned at = 0; at < SPU_LS_SIZE; at += 4) {
            unsigned x = word();
            if (n & 1) x = (x & 0x807fffffu) | ((115 + word() % 15) << 23);
            if (n % 8 == 0) x = boundaries[(at / 4 + n / 8) % 10];
            const unsigned big_endian = SPU_BSWAP32(x);
            memcpy(seed.ls + at, &big_endian, 4);
        }
        seed.gpr[0]._u32[0] = 0x1200;
        seed.host_depth = n & 1;
        /* Output pointers, overlapping in every fifth state; 1-16 inner
         * trips; both outer exits. */
        for (unsigned r = 16; r <= 19; ++r) seed.gpr[r]._u32[0] = n % 5 ? 0x4000 + (r - 16) * 0x2000 : 0x4000;
        seed.gpr[22]._u32[0] = n % 16;
        seed.gpr[21]._u32[0] = 4 * (n % 4);
        seed.gpr[20]._u32[0] = 0x8000 + 16 * (n % 64);
        void *next_split, *next_joined, *next_local;
#ifdef BUZZ_AUDIO_TEST_X86_RTZ
        _mm_setcsr(0x1f80u);
#endif
        run(&split, buzz_audio_00004F24_split, &next_split);
        run(&joined, buzz_audio_00004F24_oracle, &next_joined);
        run(&local, buzz_audio_00004F24_local, &next_local);
        if (!same(&split, next_split, &joined, next_joined)) {
            fprintf(stderr, "FAIL joined lift case=%u\n", n); return 1;
        }
        if (!same(&split, next_split, &local, next_local)) {
            fprintf(stderr, "FAIL native leaf case=%u\n", n); return 2;
        }
        if (!first_exit) first_exit = next_split;
        ++exits[next_split != first_exit];
    }
    if (!exits[0] || !exits[1]) { fprintf(stderr, "FAIL only one exit taken\n"); return 3; }
    printf("PASS 1.02 mixer loop join: 4000 complete states, split = joined = native, exits %u/%u\n",
           exits[0], exits[1]);
    return 0;
}
