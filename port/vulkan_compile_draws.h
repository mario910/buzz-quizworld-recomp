#pragma once
// Only the mutable per-draw bindings are saved. Framebuffers, sampler caches,
// descriptor pools and command buffers stay exclusively on the recording thread.
#define BUZZ_MEMBER(field) ((u8*)&s_e2 + offsetof(__typeof__(s_e2), field))
#define BUZZ_BIND_BYTES (offsetof(__typeof__(s_e2), indices) - offsetof(__typeof__(s_e2), pipeline))
// Skip the unused tail of the fragment block (up to 32 KiB per draw).
#define BUZZ_HEAD (offsetof(__typeof__(s_e2), ps_shadow) - offsetof(__typeof__(s_e2), pipeline))
#define BUZZ_TAIL (offsetof(__typeof__(s_e2), indices) - offsetof(__typeof__(s_e2), tex))
typedef struct buzz_draw {
    struct buzz_draw* next;
    __typeof__(s_eng_bound) targets;
    u8 head[BUZZ_HEAD], tail[BUZZ_TAIL];
    rsx_topology topology;
    u32 count, stride, index_count;
    size_t index_offset;
    u64 data[];
} buzz_draw;
static buzz_draw *buzz_first, *buzz_last;
static size_t buzz_draw_bytes;
static u8 buzz_read[VK_ENG_MAX_OBJ];

#ifdef __ANDROID__
#define BUZZ_COMPILE_STAGE(stage, call) BUZZ_TRACE_CALL(stage, call)
#else
#define BUZZ_COMPILE_STAGE(stage, call) (call)
#endif
static void buzz_compile(void* arg) {
    buzz_compile_job* job = (buzz_compile_job*)arg;
    vk_eng_pipe* p = job->pipe;
    u32* words = (u32*)malloc(VK_SPV_WORDS * sizeof(u32));
    char log[4096] = {0};
    if (words) {
        if (!BUZZ_COMPILE_STAGE(BUZZ_VS, buzz_translate(job->vs, RSX_SHADER_STAGE_VERTEX, &p->vs, words, log)) &&
            !BUZZ_COMPILE_STAGE(BUZZ_FS, buzz_translate(job->fs, RSX_SHADER_STAGE_FRAGMENT, &p->fs, words, log)))
            buzz_variant(p, job->topology, job->pass, job->layout);
        free(words);
    }
}

#undef BUZZ_COMPILE_STAGE

static void buzz_drain(void) {
    if (!buzz_job_count) return;
    buzz_worker_wait();
    for (unsigned i = 0; i < buzz_job_count; ++i) {
        buzz_compile_job* j = buzz_jobs + i;
        vk_eng_pipe* p = j->pipe;
        // An unused pipeline or a failed worker still gets the original path.
        if (!p->vs) vk_eng_translate(j->vs, RSX_SHADER_STAGE_VERTEX, &p->vs);
        if (!p->fs) vk_eng_translate(j->fs, RSX_SHADER_STAGE_FRAGMENT, &p->fs);
        free(j->vs);
    }
    buzz_job_count = 0;
    if (!buzz_first) return;
    u8 saved[BUZZ_BIND_BYTES];
    memcpy(saved, BUZZ_MEMBER(pipeline), sizeof saved);
    __typeof__(s_eng_bound) targets = s_eng_bound;
    buzz_replaying = 1;
    while (buzz_first) {
        buzz_draw* d = buzz_first;
        buzz_first = d->next;
        s_eng_bound = d->targets;
        memcpy(BUZZ_MEMBER(pipeline), d->head, sizeof d->head);
        memcpy(BUZZ_MEMBER(tex), d->tail, sizeof d->tail);
        memcpy(s_e2.ps_shadow, (u8*)d->data + d->index_offset + d->index_count * sizeof(u32),
               s_e2.ps_bytes ? s_e2.ps_bytes : 16u);
        buzz_uniform_reset();
        buzz_record_draw(NULL, d->topology, d->data, d->count, d->stride,
                         d->index_count ? (const u32*)((u8*)d->data + d->index_offset) : NULL,
                         d->index_count);
        free(d);
    }
    buzz_replaying = 0;
    // If the final replayed bindings are still current, the next draw can
    // reuse the immutable uniform slices just recorded for them.
    if (memcmp(BUZZ_MEMBER(pipeline), saved, sizeof saved)) {
        memcpy(BUZZ_MEMBER(pipeline), saved, sizeof saved);
        buzz_uniform_reset();
    }
    s_eng_bound = targets;
    buzz_last = NULL;
    buzz_draw_bytes = 0;
    memset(buzz_read, 0, sizeof buzz_read);
}
static void buzz_before_upload(u32 texture) {
    if (buzz_job_count && texture < VK_ENG_MAX_OBJ && buzz_read[texture]) buzz_drain();
}

static void vk_eng_draw(void* user, rsx_topology topology, const void* vertices, u32 count,
                        u32 stride, const u32* indices, u32 index_count) {
    if (buzz_job_count && s_e2.pipeline && vertices && count && stride &&
        topology >= RSX_TOPOLOGY_POINTS && topology <= RSX_TOPOLOGY_TRIANGLE_STRIP) {
        vk_eng_pipe* p = &s_epipe[s_e2.pipeline - 1];
        for (unsigned i = buzz_job_count; i; --i) {
            buzz_compile_job* j = buzz_jobs + i - 1;
            if (j->pipe == p) {
                if (!j->submitted) {
                    j->topology = (u32)topology - 1;
                    j->submitted = 1;
                    buzz_worker_submit(buzz_compile, j);
                }
                break;
            }
        }
        if (buzz_worker_done()) {
            buzz_drain();
            buzz_record_draw(user, topology, vertices, count, stride, indices, index_count);
            return;
        }
        const u64 limit = 32u << 20;
        const u64 vb = (u64)count * stride;
        const u64 ib = indices ? (u64)index_count * sizeof(u32) : 0;
        if (vb <= limit && ib <= limit) {
            size_t offset = ((size_t)vb + 3u) & ~(size_t)3u;
            size_t ps = s_e2.ps_bytes ? s_e2.ps_bytes : 16u;
            size_t bytes = sizeof(buzz_draw) + offset + (size_t)ib + ps;
            buzz_draw* d = bytes + buzz_draw_bytes <= limit ? (buzz_draw*)malloc(bytes) : NULL;
            if (d) {
                d->next = NULL;
                d->targets = s_eng_bound;
                memcpy(d->head, BUZZ_MEMBER(pipeline), sizeof d->head);
                memcpy(d->tail, BUZZ_MEMBER(tex), sizeof d->tail);
                memcpy((u8*)d->data + offset + ib, s_e2.ps_shadow, ps);
                d->topology = topology;
                d->count = count;
                d->stride = stride;
                d->index_offset = offset;
                d->index_count = ib ? index_count : 0;
                memcpy(d->data, vertices, (size_t)vb);
                if (ib) memcpy((u8*)d->data + offset, indices, (size_t)ib);
                for (unsigned u = 0; u < RSX_BE_MAX_TEXTURES; ++u)
                    if (s_e2.tex[u] < VK_ENG_MAX_OBJ) buzz_read[s_e2.tex[u]] = 1;
                if (buzz_last) buzz_last->next = d;
                else buzz_first = d;
                buzz_last = d;
                buzz_draw_bytes += bytes;
                return;
            }
        }
    }
    if (buzz_job_count) buzz_drain();
    buzz_record_draw(user, topology, vertices, count, stride, indices, index_count);
}
