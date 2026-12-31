#pragma once
#include "vulkan_compile_pool.h"
#include <cstring>

static BuzzCompilePool& buzz_pool() {
    const unsigned cores = std::thread::hardware_concurrency();
    const char* setting = std::getenv("BUZZ_VK_PARALLEL_PIPELINES");
    static BuzzCompilePool pool(setting && !std::strcmp(setting, "0") ? 0 :
                                cores > 2 ? cores - 2 : 0);
    return pool;
}
extern "C" unsigned buzz_worker_count() { return buzz_pool().size(); }
extern "C" void buzz_worker_submit(void (*fn)(void*), void* arg) { buzz_pool().submit(fn, arg); }
extern "C" int buzz_worker_done() { return buzz_pool().done(); }
extern "C" void buzz_worker_wait() { buzz_pool().wait(); }
