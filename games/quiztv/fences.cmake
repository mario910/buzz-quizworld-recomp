# The copy and the window blit are queue-ordered with an image barrier.
# A separate recording buffer lets us submit both before waiting for either.
# Present records an explicit same-queue dependency (vk_cmd_after_everything).
# Rotate the draw context here even with a single CPU submitter. Keep all
# resource retirement, readback and guest completion drains unchanged.
tv_replace("(reason==2 && vk_present_thread_enabled())"
    "(reason==2 && (vk_present_thread_enabled() || (s_vk.tv_defer && s_vk.eng_active && s_vk.present_split && !s_vk.present_readback)))")
tv_replace("    VkCommandBuffer  present_cmd;" "    VkCommandBuffer  present_cmd, tv_window_cmd;
    int tv_defer, tv_window_pending;")
tv_replace("    cai.commandPool = s_vk.present_pool;" [=[    cai.commandPool = s_vk.present_pool;
    const char* defer = getenv("QUIZTV_DEFER_FENCES");
    if (defer && !strcmp(defer,"1") &&
        pvkAllocateCommandBuffers(s_vk.device, &cai, &s_vk.tv_window_cmd) == VK_SUCCESS)
        s_vk.tv_defer = 1;]=])
tv_replace("    /* The present's own command buffer: free, since every caller has waited
     * for its copy (present_fence) first. */
    VkCommandBuffer cb = s_vk.present_cmd;"
    "    VkCommandBuffer cb = s_vk.tv_defer ? s_vk.tv_window_cmd : s_vk.present_cmd;")
# Keep the original wait before reusing sem_acquire, recording storage,
# overlay buffers and the window fence. The WSI semaphore belongs to idx.
tv_replace("static void vk_present_window(void)
{" [=[static void vk_present_window(void)
{
    if (s_vk.tv_window_pending) {
        const uint64_t start = vk_perf_now();
        pvkWaitForFences(s_vk.device, 1, &s_vk.window_fence, VK_TRUE, UINT64_MAX);
        vk_perf_add(&s_perf.window_wait_ns,start);
        s_vk.tv_window_pending = 0;
    }]=])
tv_replace("    const uint64_t window_wait=vk_perf_now();
    pvkWaitForFences(s_vk.device, 1, &s_vk.window_fence, VK_TRUE, UINT64_MAX);
    vk_perf_add(&s_perf.window_wait_ns,window_wait);" [=[    if (s_vk.tv_defer) s_vk.tv_window_pending = 1;
    else {
        const uint64_t window_wait=vk_perf_now();
        pvkWaitForFences(s_vk.device, 1, &s_vk.window_fence, VK_TRUE, UINT64_MAX);
        vk_perf_add(&s_perf.window_wait_ns,window_wait);
    }]=])
# 1 = submitted, 2 = handed to WSI, still referenced until copy fence.
# Destruction checks both values through the SDK's vk_present_wait_gpu.
tv_replace("static void vk_present_complete_locked(void)" "static void vk_present_complete_locked(int allow_defer)")
string(REPLACE "vk_present_complete_locked();" "vk_present_complete_locked(0);" body "${body}")
tv_replace("    vk_present_complete_locked(0);
    vk_mutex_unlock(&s_vk.present_mu);
}

u32 rsx_vulkan_backend_presented_center" "    vk_present_complete_locked(1);
    vk_mutex_unlock(&s_vk.present_mu);
}

u32 rsx_vulkan_backend_presented_center")
tv_replace("    const uint64_t copy_wait=vk_perf_now();
    pvkWaitForFences(s_vk.device, 1, &s_vk.present_fence, VK_TRUE, UINT64_MAX);
    vk_perf_add(&s_perf.copy_ns,copy_wait);
    __atomic_store_n(&s_vk.present_inflight, 0, __ATOMIC_RELEASE);" [=[    const int queued = s_vk.present_inflight == 2;
    if (allow_defer && !queued && s_vk.tv_defer && !s_vk.present_readback &&
        !s_vk.dump_once_inflight && s_vk.windowed && s_vk.swapchain) {
        static int logged;
        if (!logged) { logged=1; VK_LOG("Quiz TV deferred fences enabled\n"); }
        __atomic_store_n(&s_vk.present_inflight, 2, __ATOMIC_RELEASE);
    } else {
        const uint64_t copy_wait=vk_perf_now();
        pvkWaitForFences(s_vk.device, 1, &s_vk.present_fence, VK_TRUE, UINT64_MAX);
        vk_perf_add(&s_perf.copy_ns,copy_wait);
        __atomic_store_n(&s_vk.present_inflight, 0, __ATOMIC_RELEASE);
        if (queued) return;
    }]=])
