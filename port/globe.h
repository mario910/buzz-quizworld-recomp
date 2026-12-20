#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>

namespace buzz_globe {
struct Frame {
    std::string source, destination;
    std::array<std::string,4> options;
    float seconds = 0;
    bool active() const { return !destination.empty(); }
};
inline std::mutex guard;
inline Frame current;
inline std::chrono::steady_clock::time_point refreshed;
inline std::atomic<int> sound{0};
inline void publish(Frame next) {
    std::lock_guard<std::mutex> hold(guard);
    if (next.active() && next.seconds >= 0) {
        if (next.seconds == 0 && !next.source.empty()) sound.store(1);
        if (current.seconds < 3.8f && next.seconds >= 3.8f) sound.store(2);
    }
    current = std::move(next);
    refreshed = std::chrono::steady_clock::now();
}
inline Frame snapshot() {
    std::lock_guard<std::mutex> hold(guard);
    // A round can be abandoned without running its Lua epilogue.
    if (std::chrono::steady_clock::now()-refreshed > std::chrono::seconds(2)) return {};
    return current;
}
}
