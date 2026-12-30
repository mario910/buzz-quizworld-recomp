// Included in the Windows timer implementation for the pinned BCES00305
// executable. 0xA3820 calls 0xA3798, which reads *(r30+0x1c0) and passes
// that address to 0x442210. Only the guest performs its reservation and
// decides whether to exit. A wake or timeout always retries that code.
static void tv_poll_wait(uint64_t object) {
    static _Thread_local int enabled = -1, profile;
    static _Thread_local uint32_t previous, retries, blocks, timeouts;
    if (enabled < 0) {
        const char* e = getenv("QUIZTV_PPU_WAIT");
        profile = getenv("QUIZTV_FRAME_PROFILE") != NULL;
        enabled = !e || e[0] != '0';
        if (profile)
            fprintf(stderr,"[tv-poll] enabled=%d object=%08llX sites=%d size=%u\n",
                    enabled,(unsigned long long)object,s_wait_site_n,ppu_vm_size);
    }
    const uint64_t limit = ppu_vm_size ? ppu_vm_size : (1ull << 32);
    if (!enabled || s_wait_site_n || !vm_base || (object & 3) ||
        object < 0x10000 || object >= limit || object + 0x1c4 > limit) return;
    if (object != previous) {
        previous = (uint32_t)object;
        retries = 0;
    }
    if (++retries < 8) return;
    retries = 0;
    const uint32_t* field = (const uint32_t*)(vm_base + object + 0x1c0);
    uint32_t address = __builtin_bswap32(__atomic_load_n(field,__ATOMIC_ACQUIRE));
    if ((address & 3) || address < 0x10000 || (uint64_t)address + 4 > limit) return;
    for (unsigned i=0; i<2; ++i) {
        uint32_t empty = UINT32_MAX;
        if (!__atomic_compare_exchange_n(&g_ppu_wake_ea[i], &empty, address, 0,
                                         __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) continue;
        // Publish the slot before sampling. The producer may already have
        // changed the word or redirected the guest object to a new one.
        uint32_t* word = (uint32_t*)(vm_base + address);
        uint32_t seen = __atomic_load_n(word,__ATOMIC_ACQUIRE);
        if (seen != __builtin_bswap32(4u) &&
            __atomic_load_n(field,__ATOMIC_ACQUIRE) == __builtin_bswap32(address)) {
            if (!WaitOnAddress(word,&seen,sizeof seen,1) && GetLastError()==ERROR_TIMEOUT)
                ++timeouts;
            ++blocks;
            if (profile && (blocks == 1 || !(blocks & 4095)))
                fprintf(stderr,"[tv-poll] waits=%u timeouts=%u\n",blocks,timeouts);
        }
        __atomic_store_n(&g_ppu_wake_ea[i],UINT32_MAX,__ATOMIC_SEQ_CST);
        break;
    }
}
