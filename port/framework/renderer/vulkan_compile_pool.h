#pragma once
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <system_error>

// One recording thread submits jobs and drains before touching their results.
// No Vulkan queue or command buffer operations run on the workers.
class BuzzCompilePool {
    struct Task { void (*run)(void*); void* data; };
    static constexpr unsigned capacity = 128;
    Task tasks[capacity]{};
    std::mutex lock;
    std::condition_variable ready, idle;
    unsigned head = 0, queued = 0, active = 0;
    bool stop = false;
    std::thread workers[8];
    unsigned count = 0;

    void loop() {
        std::unique_lock<std::mutex> guard(lock);
        for (;;) {
            ready.wait(guard, [&]{ return queued || stop; });
            if (!queued) return;
            Task job = tasks[head];
            head = (head + 1) % capacity;
            --queued;
            ++active;
            guard.unlock();
            job.run(job.data);
            guard.lock();
            --active;
            if (!queued && !active) idle.notify_one();
        }
    }
public:
    explicit BuzzCompilePool(unsigned limit) {
        try {
            while (count < limit && count < 8) {
                workers[count] = std::thread([this]{ loop(); });
                ++count;
            }
        } catch (const std::system_error&) {} // Use available workers or run inline.
    }
    unsigned size() const { return count; }
    void submit(void (*run)(void*), void* data) {
        std::unique_lock<std::mutex> guard(lock);
        if (!count || queued == capacity) {
            guard.unlock();
            run(data);
            return;
        }
        tasks[(head + queued++) % capacity] = {run, data};
        ready.notify_one();
    }
    bool done() {
        std::lock_guard<std::mutex> guard(lock);
        return !queued && !active;
    }
    void wait() {
        std::unique_lock<std::mutex> guard(lock);
        idle.wait(guard, [&]{ return !queued && !active; });
    }
    ~BuzzCompilePool() {
        {
            std::lock_guard<std::mutex> guard(lock);
            stop = true;
        }
        ready.notify_all();
        for (auto& worker : workers) if (worker.joinable()) worker.join();
    }
};
