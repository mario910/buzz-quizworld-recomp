#pragma once
extern unsigned buzz_worker_count(void);
extern void buzz_worker_submit(void (*fn)(void*), void* arg);
extern int buzz_worker_done(void);
extern void buzz_worker_wait(void);

typedef struct {
    vk_eng_pipe* pipe;
    char* vs;
    char* fs;
    VkRenderPass pass;
    VkPipelineLayout layout;
    u32 topology;
    int submitted;
} buzz_compile_job;
static buzz_compile_job buzz_jobs[128];
static unsigned buzz_job_count;
static void buzz_drain(void);
static int buzz_defer(vk_eng_pipe* p, const char* vs, const char* fs) {
    static int workers = -1;
    if (workers < 0) {
        workers = (int)buzz_worker_count();
        VK_LOG("pipeline compiler workers=%d\n", workers);
    }
    if (!workers || !s_batch.limit ||
        (p->rs.depth_bounds_test && !s_vk.depth_bounds_ok)) return 0;
    if (buzz_job_count == 128) buzz_drain();
    VkRenderPass pass = vk_eng_render_pass(p->rt_fmt, p->rt_count);
    VkPipelineLayout layout = (p->cube_mask | p->vol_mask) ? vk_eng_split_layout() : s_g.pipe_layout;
    if (!pass || !layout) return 0;
    size_t v = strlen(vs) + 1, f = strlen(fs) + 1;
    char* copy = (char*)malloc(v + f);
    if (!copy) return 0;
    memcpy(copy, vs, v);
    memcpy(copy + v, fs, f);
    buzz_jobs[buzz_job_count++] = (buzz_compile_job){p, copy, copy + v, pass, layout, 0, 0};
    return 1;
}
