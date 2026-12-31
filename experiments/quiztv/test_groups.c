#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "../../ps3recomp/runtime/spu/spurs_job_pool.h"
#include "schedule.h"

typedef uint32_t u32;
typedef uint64_t u64;
typedef struct {
    SpursPoolRange ranges[32];
    unsigned range_count, workers, nspus;
    u32 owner, lists, jobs;
} JcGroup;
static struct SpursInst { unsigned nspus; } instance = {5};
static struct SpursInst *spurs_inst_find(u32 ea) { return ea == 1 ? &instance : NULL; }
static const char *jc_getenv(const char *key) {
    if (!strcmp(key,"SPURS_JOB_LIST_WORKERS")) return "4";
    if (!strcmp(key,"SPURS_JOB_LIST_IMAGE")) return "34";
    if (!strcmp(key,"SPURS_JOB_LIST_EXTRA_IMAGES")) return "39,32";
    return "1";
}
static u64 jc_merge_extra_images(void) { return 1ull << 39; }
static u64 words[0x30000/8];
#define AT(ea) words[(ea)/8]
static u64 vm_read64(u32 ea) {
    assert(ea < sizeof words && !(ea & 7));
    return AT(ea);
}
static u32 vm_read32(u32 ea) { return (u32)(AT(ea) >> ((ea & 4) * 8)); }
static int tv_describe(TvTask *task, const TvTask *previous) {
    (void)previous;
    task->binary = (u32)(vm_read64(task->ea) >> 3);
    return task->binary == 34 || task->binary == 39;
}
#include "groups.inc"

int main(void) {
    JcGroup g;
    AT(0x1078) = 1;
    AT(0x10000) = 0x11006;
    AT(0x10008) = 0x11016;
    AT(0x11000) = 2 | (64ull << 32);
    AT(0x11008) = 0x20000;
    AT(0x11010) = 1 | (128ull << 32);
    AT(0x11018) = 0x20100;
    AT(0x20000) = 34*8;
    AT(0x20040) = 39*8;
    AT(0x20100) = 34*8;
    assert(tv_geometry_group(0x1000,0x10000,7,&g));
    assert(g.jobs == 3 && g.lists == 2 && g.ranges[1].first_index == 9);
    AT(0x11018) = 0x20040;
    assert(tv_geometry_group(0x1000,0x10000,7,&g) && g.jobs == 2);
    AT(0x11018) = 0x20100;
    AT(0x20100) = 32*8;
    assert(tv_geometry_group(0x1000,0x10000,7,&g) && g.jobs == 2);
    AT(0x20100) = 34*8;
    const u64 stops[] = {2,5,0x800000012ull,127,0xfffffffffffffff6ull};
    for (unsigned i=0; i<sizeof stops/sizeof *stops; ++i) {
        AT(0x10008) = stops[i];
        assert(tv_geometry_group(0x1000,0x10000,7,&g) && g.lists == 1);
    }
    instance.nspus = 4;
    assert(!tv_geometry_group(0x1000,0x10000,7,&g));
    instance.nspus = 5;
    AT(0x20040) |= 1;
    assert(!tv_geometry_group(0x1000,0x10000,7,&g));
    puts("Group and barrier checks passed");
}
