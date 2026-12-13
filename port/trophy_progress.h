#pragma once

#include <atomic>
#include <cstdint>
#include <iterator>

namespace buzz_trophies {
struct Trophy {
    int id;
    const char* title;
    const char* description;
    constexpr uint64_t bit() const { return uint64_t{1} << id; }
};

inline constexpr Trophy catalog[] = {
#include "buzz_trophy_catalog.inc"
};
inline constexpr int count = static_cast<int>(std::size(catalog));
inline constexpr uint64_t catalog_bits = [] {
    uint64_t bits = 0;
    for (const auto& trophy : catalog)
        bits |= trophy.bit();
    return bits;
}();

class Progress {
public:
    uint64_t earned() const { return earned_.load(); }

    void restore(uint64_t bits) { earned_.fetch_or(bits & catalog_bits); }

    // Called only after the PS3 trophy service accepts a new unlock.
    bool unlock(int id)
    {
        if (id < 0 || id >= 64)
            return false;
        const auto bit = uint64_t{1} << id;
        if (!(catalog_bits & bit))
            return false;
        earned_.fetch_or(bit);
        if (!(announced_.fetch_or(bit) & bit))
            pending_.fetch_or(bit);
        return true;
    }

    uint64_t take_notifications()
    {
        return pending_.load() ? pending_.exchange(0) : 0;
    }

private:
    std::atomic<uint64_t> earned_{0};
    std::atomic<uint64_t> announced_{0};
    std::atomic<uint64_t> pending_{0};
};

inline Progress progress;

class Toast {
public:
    static constexpr uint64_t duration_ms = 4200;

    const Trophy* update(Progress& progress, uint64_t now)
    {
        waiting_ |= progress.take_notifications();
        if (current_ && now < expires_)
            return current_;
        current_ = nullptr;
        if (!waiting_)
            return nullptr;
        for (const auto& trophy : catalog) {
            if (waiting_ & trophy.bit()) {
                waiting_ &= ~trophy.bit();
                current_ = &trophy;
                expires_ = now + duration_ms;
                break;
            }
        }
        return current_;
    }

    uint64_t remaining(uint64_t now) const { return expires_ > now ? expires_ - now : 0; }

private:
    uint64_t waiting_ = 0;
    uint64_t expires_ = 0;
    const Trophy* current_ = nullptr;
};
}
