#pragma once
#include "../port/buzzer_led.h"
#include <chrono>
#include <cstring>
#include <vector>

// The write callback runs on the real LED worker. Await observed packets,
// never timings, and reject any report outside the known handset layout.
class LedProbe {
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<int> writes;
public:
    bool record(const void* bytes,size_t size) {
        const auto* p=static_cast<const uint8_t*>(bytes);
        if (size!=8 || p[0] || p[1] || p[6] || p[7]) return false;
        int mask=0;
        for (int i=0;i<4;++i) {
            if (p[2+i]==255) mask|=1<<i;
            else if (p[2+i]) return false;
        }
        std::lock_guard lock(mutex);
        writes.push_back(mask);
        changed.notify_one();
        return true;
    }
    bool expect(size_t n,int mask) {
        std::unique_lock lock(mutex);
        return changed.wait_for(lock,std::chrono::seconds(2),[&]{return writes.size()>=n;})
            && writes.size()==n && writes.back()==mask;
    }
};
