static void jc_pool_job(u32, int, u32, u32);
spurs_pool_job_fn tv_pool_entry(void) { return jc_pool_job; }

int tv_describe(TvTask *task, const TvTask *previous) {
    const u64 binary = vm_read64(task->ea) & ~7ull;
    task->bytes = (vm_read32(task->ea + 8) >> 16) << 4;
    if (!binary || !task->bytes || task->bytes > SPU_LS_SIZE ||
        binary > 0x10000000ull - task->bytes) return 0;
    task->binary = (u32)binary;
    if (previous && previous->binary == binary && previous->bytes == task->bytes) return 1;
    const int image = spu_workload_job_image(vm_base + binary, task->bytes);
#ifdef TV_SCHEDULE_MUSIC
    return image == 37;
#else
    return image == 34 || image == 39;
#endif
}

// Keep the SDK fingerprint check, lane-local EDGE rings, mailbox and
// reservation-aware PUT. RSX receives each packet as soon as its producer
// publishes the header, without a stage-wide output copy or end barrier.
_Thread_local int tv_host_lane;
void tv_dispatch(const TvTask *task, uint32_t chain) {
    extern void spurs_job_set_owner(uint32_t);
    spurs_job_set_owner(chain);
    tv_host_lane = 1;
    spu_workload_dispatch_job(vm_base + task->binary, task->bytes, task->ea, task->stride);
    tv_host_lane = 0;
    jc_signal_done(chain, task->index);
}
