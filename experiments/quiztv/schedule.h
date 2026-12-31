#pragma once
#include <stddef.h>
#include <stdint.h>

// Each stage owns its packet array until the last lane has returned.
// The SDK has already checked indices, extents and command barriers.
typedef struct {
    uint32_t ea, stride, binary, bytes;
    int index;
} TvTask;
typedef struct {
    unsigned next, count;
    TvTask tasks[256];
} TvStage;

static inline unsigned tv_plan(TvStage *s, const SpursPoolRange *ranges,
                               unsigned nr, unsigned count, unsigned lanes,
                               int (*describe)(TvTask *, const TvTask *)) {
    s->count = 0;
    if (!lanes || !nr || nr > 32 || count < 2 || count > 256) return 0;
    unsigned i = 0;
    const TvTask *previous = NULL;
    for (unsigned r = 0; r < nr; ++r) {
        const SpursPoolRange *p = ranges + r;
        if (!p->count || p->count > count-i || p->stride < 64 ||
            p->stride > 256 || (p->stride & 15) || (p->first & 15) ||
            p->first < 65536 || p->first_index < 0 ||
            (uint64_t)p->first_index + p->count > INT32_MAX ||
            (uint64_t)p->first + (uint64_t)p->stride*p->count > 0xe0000000ull)
            return 0;
        for (unsigned j = 0; j < p->count; ++j) {
            TvTask *task = &s->tasks[i++];
            task->ea = p->first + j*p->stride;
            task->index = p->first_index + (int)j;
            task->stride = p->stride;
            if (!describe(task, previous)) return 0;
            previous = task;
        }
    }
    if (i != count) return 0;
    s->next = 0;
    s->count = count;
    return count < lanes ? count : lanes;
}

static inline const TvTask *tv_take(TvStage *s) {
    unsigned n = __atomic_fetch_add(&s->next, 1, __ATOMIC_RELAXED);
    return n < s->count ? &s->tasks[n] : NULL;
}
