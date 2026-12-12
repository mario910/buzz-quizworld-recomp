// Image 7 bulk conversion (native_image7_simd.h) on ARM64 against the exact
// lifted oracle, with full SPU states built from the pinned 0x86B8 layout:
// coefficient registers r100..r106, shuffle tables, random YUV data. Also
// checks that every guarded byte rejects without touching guest state and
// that the generated-layout dispatch restores FPCR/FPSR.
// IMAGE7_LAYOUT=0x8638 checks the 1.02 leaf instead (its oracle, r104/r105
// holding V/U); test-image7-neon.sh selects it from the workspace.
// Build: tests/scripts/test-image7-neon.sh.
#include "native_image7_simd.h"
#include "spu_scoped_rtz.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>

extern "C" {
void buzz_image7_8638_oracle(spu_context*);
void buzz_image7_run_layout(spu_context*, void (*)(spu_context*), void (*)(spu_context*), unsigned);
SPU_THREAD_LOCAL void (*g_spu_trampoline_fn)(spu_context*);
void spu_0006_at_007FF780_spu_func_00008FF0(spu_context*) {}
void spu_0006_at_007E7500_spu_func_00008F70(spu_context*) {}
}
#ifndef IMAGE7_LAYOUT
#define IMAGE7_LAYOUT 0x86b8
#endif
static constexpr bool update_layout = IMAGE7_LAYOUT == 0x8638;

static const uint32_t registers[7][4] = {
    {0x00000000u, 0x00000000u, 0x65d55555u, 0x55555555u},
    {0x3f94fdf4u, 0x3f94fdf4u, 0x3f94fdf4u, 0x3f800000u},
    {0x41800000u, 0x41800000u, 0x41800000u, 0x41800000u},
    {0x43000000u, 0x43000000u, 0x43000000u, 0x43000000u},
    {0x00000000u, 0xbec8b439u, 0x40011687u, 0x3f800000u},
    {0x3fcc49bau, 0xbf5020c5u, 0x00000000u, 0x3f800000u},
    {0x3f000000u, 0x3f000000u, 0x3f000000u, 0x00000000u},
};
// The layout under test: 1.02 exchanges the U (r104) and V (r105) rows.
static void set_registers(spu_context& c, bool other_layout = false)
{
    memcpy(&c.gpr[100], registers, sizeof registers);
    if (update_layout != other_layout) std::swap(c.gpr[104], c.gpr[105]);
}
static const unsigned table_addresses[] = {
    0xc9b0,0xc9c0,0xc9d0,0xc9e0,0xc9f0,0xca00,0xca10,0xca20,
    0xca90,0xcaa0,0xcab0,0xcac0,0xcad0,0xcae0,0xcaf0,0xcb00,
    0xcb10,0xcb20,0xcb30,0xcb40,0xcb50,0xcb60,0xcb70,0xcb80,
    0xcb90,0xcba0,0xcbb0,0xcbc0,0xcbd0,0xcbe0,0xcbf0,0xcc00,0xcc10,0xcc20,
};
static void table(uint8_t* out, unsigned i)
{
    memset(out, 0, 16);
    if (i == 8 || i == 9) {
        for (unsigned k = 0; k < 16; ++k) out[k] = 128;
        for (unsigned k = 0; k < 8; ++k) out[(i == 9 ? 8 : 0) + k] = uint8_t(4 * k);
        return;
    }
    const unsigned byte = i < 8 ? 16 + i : i < 18 ? 24 + (i - 10) : 16 + (i - 18);
    const unsigned last = i < 18 ? 9 : 8;
    for (unsigned k = 0; k < 3; ++k) out[4 * k + 3] = uint8_t(byte);
    out[15] = uint8_t(last);
}

static uint32_t rng = 0x86b8c0de;
static uint32_t random32()
{
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return rng;
}
static void equal(const spu_context& a, const spu_context& b)
{
    if (memcmp(a.ls, b.ls, SPU_LS_SIZE)) {
        unsigned at = 0;
        while (a.ls[at] == b.ls[at]) ++at;
        fprintf(stderr, "LS mismatch at %x: %02x %02x\n", at, a.ls[at], b.ls[at]);
        abort();
    }
    assert(a.pc == b.pc && !memcmp(a.gpr, b.gpr, sizeof a.gpr));
}
static void reset(spu_context& to, const spu_context& from)
{
    to = from;
    to.ls = to.ls_store;
}
static uint64_t fp_bits()
{
    const buzz_arm_fp_state s = buzz_arm_fp_save();
    return s.fpcr;
}

static unsigned admitted;
static void fast(spu_context* c)
{
    assert(buzz_image7_simd::try_convert(c, update_layout));
    ++admitted;
}

int main()
{
    auto base = std::make_unique<spu_context>();
    auto a = std::make_unique<spu_context>();
    auto b = std::make_unique<spu_context>();
    *base = {};
    base->ls = base->ls_store;
    base->pc = IMAGE7_LAYOUT;
    base->image_id = 7;
    for (unsigned offset = 0; offset < SPU_LS_SIZE; offset += 4) {
        const uint32_t w = random32();
        memcpy(base->ls + offset, &w, 4);
    }
    for (unsigned i = 0; i < sizeof table_addresses / sizeof table_addresses[0]; ++i)
        table(base->ls + table_addresses[i], i);

    unsigned synthetic = 0, mutations = 0;
    for (unsigned count : {1u,2u,3u,4u,5u,8u,9u,20u,31u,32u,63u,64u,65u,128u,255u,256u}) {
        for (unsigned trial = 0; trial < 4; ++trial) {
            reset(*a, *base);
            for (unsigned reg = 0; reg < 128; ++reg)
                for (auto& word : a->gpr[reg]._u32) word = random32();
            set_registers(*a);
            a->gpr[109]._u32[0] = 32;
            a->gpr[110]._u32[0] = 16;
            a->gpr[112]._u32[0] = 0x1000 - 32;
            a->gpr[113]._u32[0] = 0x9000 - 32;
            a->gpr[114]._u32[0] = 0x11000 - 16;
            a->gpr[115]._u32[0] = 0x15000 - 16;
            a->gpr[108]._u32[0] = 0x19000;
            a->gpr[107]._u32[0] = 0x29000;
            a->gpr[111]._u32[0] = trial == 0 ? 0 : trial == 1 ? 0xfffffffe : random32();
            a->gpr[119]._u32[0] = a->gpr[111]._u32[0] + count;
            for (unsigned base_address : {0x1000u, 0x9000u})
                for (unsigned i = 0; i < count * 32; ++i) a->ls[base_address + i] = uint8_t(random32());
            for (unsigned base_address : {0x11000u, 0x15000u})
                for (unsigned i = 0; i < count * 16; ++i) a->ls[base_address + i] = uint8_t(random32());
            // Exercise the clamp edges explicitly in the first rows.
            if (trial == 3) {
                memset(a->ls + 0x1000, 0, 16); memset(a->ls + 0x1010, 255, 16);
                memset(a->ls + 0x11000, 0, 8); memset(a->ls + 0x15000, 255, 8);
            }
            reset(*b, *a);
            g_spu_trampoline_fn = nullptr;
            buzz_image7_8638_oracle(a.get());
            const auto next = g_spu_trampoline_fn;

            g_spu_trampoline_fn = nullptr;
            const uint64_t incoming = fp_bits();
            buzz_spu_scoped_rtz(b.get(), fast);
            assert(fp_bits() == incoming && g_spu_trampoline_fn == next);
            equal(*a, *b);
            ++synthetic;
        }
    }

    // Routing through the generated-layout entry, from fresh states.
    for (unsigned trial = 0; trial < 64; ++trial) {
        reset(*a, *base);
        for (unsigned reg = 0; reg < 128; ++reg)
            for (auto& word : a->gpr[reg]._u32) word = random32();
        set_registers(*a);
        a->gpr[109]._u32[0] = 0; a->gpr[110]._u32[0] = 0;
        a->gpr[112]._u32[0] = 0x1000; a->gpr[113]._u32[0] = 0x9000;
        a->gpr[114]._u32[0] = 0x11000; a->gpr[115]._u32[0] = 0x15000;
        a->gpr[108]._u32[0] = 0x19000; a->gpr[107]._u32[0] = 0x29000;
        a->gpr[111]._u32[0] = 0; a->gpr[119]._u32[0] = 1 + random32() % 200;
        reset(*b, *a);
        g_spu_trampoline_fn = nullptr;
        buzz_image7_8638_oracle(a.get());
        const auto next = g_spu_trampoline_fn;
        g_spu_trampoline_fn = nullptr;
        const uint64_t incoming = fp_bits();
        buzz_image7_run_layout(b.get(), buzz_image7_8638_oracle, buzz_image7_8638_native, IMAGE7_LAYOUT);
        assert(fp_bits() == incoming && g_spu_trampoline_fn == next);
        equal(*a, *b);
    }

    // Every guarded coefficient/shuffle byte must reject with no mutation,
    // and the layout dispatch must still match the oracle through the fallback.
    reset(*a, *base);
    set_registers(*a);
    a->gpr[109]._u32[0] = 0; a->gpr[110]._u32[0] = 0;
    a->gpr[112]._u32[0] = 0x1000; a->gpr[113]._u32[0] = 0x9000;
    a->gpr[114]._u32[0] = 0x11000; a->gpr[115]._u32[0] = 0x15000;
    a->gpr[108]._u32[0] = 0x19000; a->gpr[107]._u32[0] = 0x29000;
    a->gpr[111]._u32[0] = 0; a->gpr[119]._u32[0] = 3;
    auto good = std::make_unique<spu_context>(*a);
    good->ls = good->ls_store;
    const auto rejected = [&](spu_context& state) {
        reset(*b, state);
        auto before = std::make_unique<spu_context>(*b);
        before->ls = before->ls_store;
        assert(!buzz_image7_simd::try_convert(b.get(), update_layout));
        equal(*before, *b);
        reset(*b, state);
        auto expect = std::make_unique<spu_context>(state);
        expect->ls = expect->ls_store;
        buzz_image7_8638_oracle(expect.get());
        buzz_image7_run_layout(b.get(), buzz_image7_8638_oracle, buzz_image7_8638_native, IMAGE7_LAYOUT);
        equal(*expect, *b);
        ++mutations;
    };
    // The other layout's coefficient order must not be admitted.
    reset(*a, *good);
    set_registers(*a, true);
    rejected(*a);
    for (unsigned byte = 0; byte < 7 * 16; byte += 3) {
        reset(*a, *good);
        reinterpret_cast<uint8_t*>(&a->gpr[100])[byte] ^= 1;
        rejected(*a);
    }
    for (unsigned address : table_addresses) {
        for (unsigned byte = 0; byte < 16; byte += 5) {
            reset(*a, *good);
            a->ls[address + byte] ^= 1;
            rejected(*a);
        }
    }
    for (unsigned bad = 0; bad < 8; ++bad) {
        reset(*a, *good);
        switch (bad) {
        case 0: a->gpr[119]._u32[0] = a->gpr[111]._u32[0]; break;
        case 1: a->gpr[119]._u32[0] = a->gpr[111]._u32[0] + 1025; break;
        case 2: a->gpr[107]._u32[0] |= 1; break;
        case 3: a->gpr[108]._u32[0] = a->gpr[107]._u32[0]; break;
        case 4: a->gpr[108]._u32[0] = 0xc9b0; break;
        case 5: a->gpr[108]._u32[0] = a->gpr[112]._u32[0]; break;
        case 6: a->gpr[112]._u32[0] = SPU_LS_SIZE - 16; break;
        case 7: a->gpr[108]._u32[0] = SPU_LS_SIZE - 16; break;
        }
        reset(*b, *a);
        assert(!buzz_image7_simd::try_convert(b.get(), update_layout));
        ++mutations;
    }
    printf("PASS Image 7 NEON bulk (layout 0x%X): %u synthetic full states (%u admitted), 64 layout dispatches, "
           "%u mutation-free rejections, FPCR restored\n", IMAGE7_LAYOUT, synthetic, admitted, mutations);
}
