#include "../../ps3recomp/runtime/spu/spurs_job_pool.h"
#include "schedule.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <thread>

static int describe(TvTask *task, const TvTask *) {
    task->binary = task->stride == 64 ? 34 : 39;
    task->bytes = 128;
    return task->index != 999;
}

int main() {
    TvStage stage{};
    SpursPoolRange ranges[] = {{0x10000,64,100,10}, {0x20000,256,156,120}};
    std::atomic<unsigned> hits[256]{};
    constexpr int cycles = 128;
    for (int i = 0; i < cycles; ++i) {
        assert(tv_plan(&stage, ranges, 2, 256, 4, describe) == 4);
        std::thread lanes[4];
        std::atomic<unsigned> ready{0};
        for (auto &lane : lanes) lane = std::thread([&] {
            ++ready;
            while (ready.load() != 4) std::this_thread::yield();
            while (auto task = tv_take(&stage)) {
                unsigned n = unsigned(task - stage.tasks);
                bool first = n < 100;
                assert(task->binary == (first ? 34 : 39));
                assert(task->index == int(n + (first ? 10 : 20)));
                assert(task->ea == (first ? 0x10000+n*64 : 0x20000+(n-100)*256));
                ++hits[n];
            }
        });
        for (auto &lane : lanes) lane.join();
    }
    for (auto &hit : hits) assert(hit == cycles);
    assert(!tv_plan(&stage, ranges, 2, 257, 4, describe));
    assert(!stage.count);
    assert(!tv_plan(&stage, ranges, 2, 255, 4, describe));
    assert(!tv_plan(&stage, ranges, 2, 256, 0, describe));
    ranges[1].first_index = 990;
    assert(!tv_plan(&stage, ranges, 2, 256, 4, describe));
    assert(!stage.count);
    ranges[0].count = 2;
    assert(tv_plan(&stage, ranges, 1, 2, 4, describe) == 2);
    ranges[0].first = 0xffffffc0;
    assert(!tv_plan(&stage, ranges, 1, 2, 4, describe));
    assert(!stage.count);
    puts("Host scheduler passed 32768 claims and fallback checks");
}
