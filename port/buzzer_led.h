#pragma once
#include <array>
#include <cstdint>
#include <mutex>
#ifndef __ANDROID__
#include <condition_variable>
#include <cstdio>
#include <system_error>
#include <thread>
#endif

namespace buzz_hid {
// HIDAPI and Windows expect an ID byte even for unnumbered reports.
// USB control transfers send just the seven bytes that follow it.
using LedReport = std::array<uint8_t,8>;
constexpr LedReport led_report(unsigned mask) {
    LedReport report{};
    for (unsigned i=0;i<4;++i) if (mask & (1u<<i)) report[2+i]=0xff;
    return report;
}

// Keep the latest game state even with the receiver unplugged. Slow output
// never holds the input router lock or queues obsolete flashes.
class Lights {
    std::mutex mutex;
    uint8_t desired=0;
#ifndef __ANDROID__
    std::mutex lifetime;
    std::condition_variable changed;
    std::thread worker;
    bool stopping=false;
#endif
public:
    void set(uint8_t mask) {
        std::lock_guard lock(mutex);
        if (desired==(mask&15)) return;
        desired=mask&15;
#ifndef __ANDROID__
        changed.notify_one();
#endif
    }
    uint8_t get() {
        std::lock_guard lock(mutex);
        return desired;
    }
#ifndef __ANDROID__
    template<class Write> void attach(unsigned slot,Write write,int initial=-1) {
        std::lock_guard guard(lifetime);
        if (worker.joinable()) return;
        stopping=false;
        try {
            worker=std::thread([this,slot,write,initial] {
                int last=initial;
                for (;;) {
                    std::unique_lock lock(mutex);
                    changed.wait(lock,[&]{return stopping || desired!=last;});
                    const bool done=stopping;
                    const int mask=done?0:desired;
                    lock.unlock();
                    if (mask!=last && !write(led_report(mask))) {
                        std::fprintf(stderr,"[buzz-hid] receiver %u: LED write failed, keeping input active\n",slot+1);
                        if (!done && last>0) write(led_report(0));
                        return;
                    }
                    if (done) return;
                    last=mask;
                }
            });
        } catch (const std::system_error&) {
            std::fprintf(stderr,"[buzz-hid] receiver %u: LED thread unavailable\n",slot+1);
        }
    }
    void detach() {
        std::lock_guard guard(lifetime);
        if (!worker.joinable()) return;
        {
            std::lock_guard lock(mutex);
            stopping=true;
        }
        changed.notify_one();
        worker.join();
    }
    ~Lights(){detach();}
#endif
};
inline Lights lights[2];
}
