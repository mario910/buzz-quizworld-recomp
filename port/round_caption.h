#pragma once
#include <atomic>
#include <mutex>
#include <string>

namespace buzz_caption {
struct Frame {
    std::string title;
    float seconds=0;
};
inline std::mutex lock;
inline Frame current;
inline std::string unsupported;
inline void reject(const std::string& title){
    std::lock_guard<std::mutex> guard(lock);
    unsupported=title;
    if(current.title==title)current={};
}
inline std::atomic<bool> available{false};

inline bool update(const char* title,float seconds){
    std::lock_guard<std::mutex> guard(lock);
    if(!available || !*title || unsupported==title || !(seconds>=0 && seconds<36)){
        current={};
        return false;
    }
    current={title,seconds};
    return true;
}
inline Frame snapshot(){
    std::lock_guard<std::mutex> guard(lock);
    return current;
}
}
