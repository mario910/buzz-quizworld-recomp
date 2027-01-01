#include <assert.h>
#include "../../ps3recomp/runtime/spu/spurs_job_pool.h"
#include "schedule.h"

typedef uint32_t u32;
typedef uint64_t u64;
enum { SPU_LS_SIZE = 256 * 1024 };
static unsigned char vm_base[4096];
static int image, finished;
static u64 vm_read64(u32 ea) { return ea == 0x10000 ? 128 : 256; }
static u32 vm_read32(u32 ea) { return 4u << 16; }
static int spu_workload_job_image(const unsigned char *p, u32 bytes) {
    assert(bytes == 64);
    return p == vm_base + 128 ? image : 32;
}
static void jc_pool_job(u32 a, int b, u32 c, u32 d) {}
void spurs_job_set_owner(u32 chain) { assert(chain == 7); }
extern _Thread_local int tv_host_lane;
static void spu_workload_dispatch_job(const unsigned char *p, u32 bytes, u32 ea, u32 stride) {
    assert(tv_host_lane && p == vm_base + 128 && bytes == 64 && ea == 0x10000 && stride == 64);
}
static void jc_signal_done(u32 chain, int index) {
    assert(!tv_host_lane && chain == 7 && index == 4);
    ++finished;
}
#include "dispatch.inc"

int main(void) {
    TvStage stage;
    SpursPoolRange range = {0x10000, 64, 2, 4};
    TvTask t = {.ea=range.first, .stride=range.stride, .index=4};
    for (image = 32; image <= 44; ++image) {
#ifdef TV_SCHEDULE_MUSIC
        int geometry = image == 37;
#else
        int geometry = image == 34 || image == 39;
#endif
        assert(tv_describe(&t, NULL) == geometry);
        if (geometry) tv_dispatch(&t, 7);
        // A trailing animation job must return the entire list to the SDK.
        assert(!tv_plan(&stage, &range, 1, 2, 4, tv_describe) && !stage.count);
    }
    assert(finished);
}
