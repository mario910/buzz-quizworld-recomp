#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../port/vulkan_compile_pool.h"
#include <cassert>
#include <atomic>
#include <future>

struct Job {
    std::atomic<int> calls{0};
    static void run(void* data) { ++static_cast<Job*>(data)->calls; }
};

int main() {
    for (unsigned workers : {0u, 2u, 12u}) {
        Job jobs[300];
        {
            BuzzCompilePool pool(workers);
            assert(pool.size() <= 8);
            for (auto& job : jobs) pool.submit(Job::run, &job);
            pool.wait();
            assert(pool.done());
            for (auto& job : jobs) {
                assert(job.calls == 1);
                pool.submit(Job::run, &job);
            }
        }
        for (auto& job : jobs) assert(job.calls == 2);
    }
    BuzzCompilePool pool(2);
    if (pool.size() == 2) {
        std::promise<void> blocked, release;
        auto future = release.get_future();
        struct Gate { std::promise<void>& blocked; std::future<void>& release; };
        Gate gate{blocked, future};
        pool.submit([](void* data) {
            auto& g = *static_cast<Gate*>(data);
            g.blocked.set_value();
            g.release.wait();
        }, &gate);
        blocked.get_future().wait();
        assert(!pool.done());
        pool.submit([](void* data) { static_cast<std::promise<void>*>(data)->set_value(); }, &release);
        pool.wait();
    }
}
