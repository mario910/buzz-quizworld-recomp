#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef uint32_t u32, VkPipelineLayout, VkRenderPass, rsx_topology;
typedef uint64_t u64;
typedef unsigned char u8;
enum { RSX_TOPOLOGY_POINTS = 1, RSX_TOPOLOGY_TRIANGLE_STRIP = 5,
       RSX_SHADER_STAGE_VERTEX = 1, RSX_SHADER_STAGE_FRAGMENT = 2,
       VK_SPV_WORDS = 64, VK_ENG_MAX_OBJ = 32, RSX_BE_MAX_TEXTURES = 2 };
#define VK_LOG(...) ((void)0)
typedef struct {
    u32 vs, fs, rt_fmt, rt_count, cube_mask, vol_mask;
    struct { int depth_bounds_test; } rs;
} vk_eng_pipe;
static vk_eng_pipe s_epipe[2];
static struct { int depth_bounds_ok; } s_vk;
static struct { int limit; } s_batch = {1};
static struct { u32 pipe_layout; } s_g = {10};
static struct { u32 target; } s_eng_bound;
static struct {
    u32 pipeline, ps_bytes;
    u8 vs_shadow[16], ps_shadow[64];
    u32 tex[2], scissor, indices;
} s_e2;
static int buzz_replaying;
static void buzz_uniform_reset(void) {}
static u32 vk_eng_render_pass(u32 fmt, u32 count) { return 1; }
static u32 vk_eng_split_layout(void) { return 20; }
#include "../port/vulkan_compile_jobs.h"

// Complete the second pipeline first to expose accidental reordering.
static unsigned pending, recorded;
static void (*work)(void*);
static void* args[2];
unsigned buzz_worker_count(void) { return 2; }
void buzz_worker_submit(void (*fn)(void*), void* arg) {
    assert(pending < 2);
    work = fn;
    args[pending++] = arg;
}
int buzz_worker_done(void) { return pending == 0; }
void buzz_worker_wait(void) { while (pending) work(args[--pending]); }

static int vk_eng_translate(const char* src, int stage, u32* module) {
    assert(src[0] == 'A' || src[0] == 'B');
    *module = stage;
    return 0;
}
static int buzz_translate(const char* src, int stage, u32* module, u32* words, char* log) {
    if (*src == 'B' && stage == 2) return -1; // exercise synchronous retry
    return vk_eng_translate(src, stage, module);
}
static void buzz_variant(vk_eng_pipe* p, u32 topo, u32 pass, u32 layout) {
    assert(topo == 0 && pass == 1 && layout == 10);
}
static void buzz_record_draw(void* user, rsx_topology topo, const void* vertices, u32 count,
                             u32 stride, const u32* indices, u32 index_count) {
    const unsigned id = ++recorded;
    assert(buzz_replaying && pending == 0 && s_e2.pipeline == id);
    assert(s_epipe[id-1].vs == 1 && s_epipe[id-1].fs == 2);
    assert(s_eng_bound.target == id && s_e2.scissor == id);
    assert(s_e2.vs_shadow[0] == id && s_e2.ps_shadow[15] == id);
    assert(count == 1 && stride == 3 && *(const u8*)vertices == id);
    if (id == 1) assert(index_count == 1 && indices[0] == 7);
    else assert(!index_count && !indices);
}
#include "../port/vulkan_compile_draws.h"

int main(void) {
    u32 index = 7;
    u8 vertices[3] = {0};
    for (unsigned id = 1; id <= 2; ++id) {
        char source[] = "A";
        source[0] += id - 1;
        s_epipe[id-1].cube_mask = id - 1;
        assert(buzz_defer(s_epipe + id - 1, source, source));
        source[0] = 'X';
        s_e2.pipeline = s_e2.scissor = s_eng_bound.target = id;
        s_e2.vs_shadow[0] = s_e2.ps_shadow[15] = vertices[0] = (u8)id;
        s_e2.tex[0] = id + 2;
        s_e2.ps_bytes = id == 1 ? 0 : 32;
        vk_eng_draw(NULL, id, vertices, 1, 3, id == 1 ? &index : NULL, id == 1);
    }
    index = vertices[0] = 0;
    s_e2.scissor = s_eng_bound.target = 9;
    buzz_before_upload(8);
    assert(!recorded);
    buzz_before_upload(3);
    assert(recorded == 2 && !buzz_first && !buzz_job_count && !buzz_replaying);
    assert(s_e2.scissor == 9 && s_eng_bound.target == 9);
    s_batch.limit = 0;
    assert(!buzz_defer(s_epipe, "A", "B"));
}
