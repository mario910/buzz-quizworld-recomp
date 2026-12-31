#pragma once
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

// The recorder needs the translated words immediately, but the next process
// is the first reader of the disk copy. Never hold the translator lock for I/O
// on the normal write path. Bound queued copies independently of the SDK map.
class BuzzShaderWriter {
    using Words = std::vector<unsigned int>;
    using Store = void (*)(const std::string&, const std::string&, const Words&);
    struct Entry {
        std::string path, key;
        Words words;
        size_t bytes() const { return path.size() + key.size() + words.size() * sizeof(unsigned int); }
    };
    static constexpr size_t limit = 4 * 1024 * 1024;
    Store store;
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<Entry> queue;
    size_t pending = 0;
    bool stopping = false;
    std::thread worker;

    void run() {
        std::unique_lock lock(mutex);
        for (;;) {
            changed.wait(lock, [&]{ return stopping || !queue.empty(); });
            if (queue.empty()) return;
            auto entry = std::move(queue.front());
            queue.pop_front();
            lock.unlock();
            store(entry.path, entry.key, entry.words);
            lock.lock();
            pending -= entry.bytes();
            changed.notify_all();
        }
    }

public:
    explicit BuzzShaderWriter(Store fn, bool enabled) : store(fn) {
        if (enabled) {
            try {
                worker = std::thread([this]{ run(); });
            } catch (const std::system_error&) {
                // A constrained host can keep the synchronous SDK path.
            }
        }
    }
    ~BuzzShaderWriter() {
        if (!worker.joinable()) return;
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        changed.notify_all();
        worker.join();
    }
    void flush() {
        std::unique_lock lock(mutex);
        changed.wait(lock, [&]{ return !pending; });
    }
    void write(const std::string& path, const std::string& key, const Words& words) {
        if (worker.joinable()) {
            std::unique_lock lock(mutex);
            if (queue.size() < 256 && path.size() + key.size() + words.size() * sizeof(unsigned int) <= limit - pending) {
                queue.push_back({path, key, words});
                pending += queue.back().bytes();
                lock.unlock();
                changed.notify_all();
                return;
            }
        }
        store(path, key, words);
    }
};
