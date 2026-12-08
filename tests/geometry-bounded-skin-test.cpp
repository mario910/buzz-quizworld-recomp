#include "geometry-test-fp.h"
#define SPU_LS_DEBUG_HOOKS 0
#include "../port/native_geometry_host_skin_job.h"
#include <cassert>
#include <cstdio>
using namespace buzz;
static void compare_rigid_normalization()
{
    // Around 2^-63 the squared X component crosses the minimum normal.
    // Exercise uniform blocks, mixed ordinary/underflow lanes and final masks.
    const uint32_t inputs[] = {
        0, 0x80000000, 1, 0x807fffff, 0x00800000, 0x1fffffff, 0x20000000,
        0x20000001, 0xa0000000, 0x3f800000, 0xbf800000, 0x49800000, 0x49800001
    };
    constexpr unsigned count = sizeof(inputs) / sizeof(inputs[0]);
    v8 matrix[12];
    for (unsigned i = 0; i < 12; ++i)
        matrix[i] = v8_set(i == 0 || i == 5 || i == 10 ? 0x3f800000 : 0);
    for (unsigned first = 0; first < count; ++first) {
        for (unsigned step : {0u, 1u}) {
            uint32_t bits[8];
            for (unsigned lane = 0; lane < 8; ++lane) bits[lane] = inputs[(first + step * lane) % count];
            const auto x = _mm256_loadu_si256(reinterpret_cast<const v8*>(bits));
            for (unsigned active = 1; active <= 8; ++active) {
                GeometryHostSoA8 exact{{x, v8_set(0x80000000), v8_set(0), v8_set(0xffffffff)}};
                auto bounded = exact;
                auto identity = exact;
                const v8 mask = _mm256_cmpgt_epi32(v8_set(active), _mm256_setr_epi32(0,1,2,3,4,5,6,7));
                transform_geometry_host_object_value<false>(exact, matrix, true, mask);
                transform_geometry_host_object_value<true>(bounded, matrix, true, mask);
                transform_geometry_host_object_value<true, true>(identity, matrix, true, mask);
                assert(!memcmp(&exact, &bounded, sizeof(exact)));
                assert(!memcmp(&exact, &identity, sizeof(exact)));
            }
        }
    }
    puts("PASS 208 rigid blocks across square underflow, direction bounds and inactive tails");
}

static void compare_translation()
{
    const uint32_t inputs[] = {0, 0x80000000, 1, 0x807fffff, 0x00800000, 0x80800000,
                               0x3f800000, 0xbf800000, 0x4e800000, 0xce800000, 0x4e800001, 0x7fffffff};
    constexpr unsigned count = sizeof(inputs) / sizeof(inputs[0]);
    for (uint32_t shift : {0u, 0x80000000u, 0x007fffffu, 0x3e800000u, 0xce800000u}) {
        v8 matrix[12];
        for (unsigned i = 0; i < 12; ++i)
            matrix[i] = v8_set(i % 4 == 3 ? shift : i % 5 == 0 ? 0x3f800000 : 0x80000000);
        for (unsigned first = 0; first < count; ++first) {
            GeometryHostSoA8 initial;
            for (unsigned axis = 0; axis < 4; ++axis) {
                uint32_t bits[8];
                for (unsigned lane = 0; lane < 8; ++lane)
                    bits[lane] = inputs[(first + axis + lane % 3) % count];
                initial.component[axis] = _mm256_loadu_si256(reinterpret_cast<const v8*>(bits));
            }
            const auto mask = _mm256_cmpgt_epi32(v8_set(first % 8 + 1), _mm256_setr_epi32(0,1,2,3,4,5,6,7));
            auto exact = initial, shifted = initial;
            transform_geometry_host_object_value(exact, matrix, false, mask);
            if (transform_geometry_bounded_position<true>(shifted, matrix, mask))
                assert(!memcmp(&exact, &shifted, sizeof(exact)));
            else
                assert(!memcmp(&initial, &shifted, sizeof(initial)));
        }
    }
    puts("PASS translated positions with signed zeros, arbitrary W, masked tails and rejected bounds");
}

int main() {
    buzz_test_enter_rtz(); compare_rigid_normalization(); compare_translation(); uint32_t state=0x45321;
    auto random=[&]() {state^=state<<13;state^=state>>17;state^=state<<5;return state;};
    const uint32_t edge[]={0,0x80000000,1,0x007fffff,0x00800000,0x80800000,
        0x3f800000,0xbf800000,0x4e800000,0xce800000,0x4e800001,0x7f7fffff,
        0xff7fffff,0x7f800000,0xff800000,0xffffffff};
    unsigned compared=0;
    for(unsigned trial=0;trial<20000;++trial) {
        v8 matrix[12]; GeometryHostSoA8 a,b;
        for(auto& coefficient:matrix) {
            uint32_t word[8];
            for(auto& w:word) {auto r=random();w=(r&0x80000000)|((r&0x7fffffff)%0x4f800001u);}
            coefficient=_mm256_loadu_si256(reinterpret_cast<const v8*>(word));
        }
        for(auto& component:a.component) {
            uint32_t word[8];
            for(auto& w:word) {auto r=random();w=trial%4==0?edge[r%16]:(r&0x80000000)|((r&0x7fffffff)%0x4e800001u);}
            component=_mm256_loadu_si256(reinterpret_cast<const v8*>(word));
        }
        b=a;
        const auto mask=_mm256_cmpgt_epi32(v8_set(trial%8+1),_mm256_setr_epi32(0,1,2,3,4,5,6,7));
        transform_geometry_host_weighted_value<false>(a,matrix,trial%2,mask);
        transform_geometry_host_weighted_value<true>(b,matrix,trial%2,mask);
        for(unsigned component=0;component<4;++component) {
            uint32_t x[8],y[8];
            _mm256_storeu_si256(reinterpret_cast<v8*>(x),a.component[component]);
            _mm256_storeu_si256(reinterpret_cast<v8*>(y),b.component[component]);
            for(unsigned lane=0;lane<8;++lane) {
                if(x[lane]!=y[lane]) {printf("trial=%u component=%u lane=%u words=%08X/%08X\n",trial,component,lane,x[lane],y[lane]);return 1;}
                ++compared;
            }
        }
    }
    printf("PASS bounded weighted skin: %u component words, points/directions/tails/zeros/extended input fallback\n",compared);
}
