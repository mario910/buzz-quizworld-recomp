# Add publication points to the SDK timeline. The stock drain span omits
# short attempts, which matter when measuring latency from PUT to GET.
function(tv_fifo_trace)
    set(source "${method_output}")
    file(READ "${source}" body)
    # Pair with the release store in tv_publish_block. Fetch the packet
    # header before observing any of its arguments in guest memory.
    tv_replace("        u32 w = vm_read32(ea);
        /* Only remember offsets BELOW put" [=[        u32 w = (ea & 3u) ? vm_read32(ea) :
            __builtin_bswap32(__atomic_load_n((const u32 *)(vm_base + ea), __ATOMIC_ACQUIRE));
        /* Only remember offsets BELOW put]=])
    foreach(side IN ITEMS ppu spu)
        if(side STREQUAL "ppu")
            set(kind 101)
        else()
            set(kind 102)
        endif()
        set(anchor "atomic_fetch_add_explicit(&s_${side}_put_kicks, 1, memory_order_relaxed);")
        tv_replace("${anchor}" "${anchor}
        if (PS3_FT_ON()) {
            const uint64_t stamp = ps3_ft_now();
            ps3_ft_span(${kind}, GetCurrentThreadId(), vm_read32(GCM_CONTROL_GUEST_ADDR), 0, stamp, stamp);
        }")
    endforeach()
    tv_replace("void gcm_note_spu_put(u32 ea, u32 size)
{" [=[
// Only advertise a waiter when the frame thread is about to sleep.
// Ignore unrelated transfers before any fence or access to guest data.
static uint64_t tv_sleep_token;
static int tv_selective_wake;
void buzz_gcm_dma_published(uint32_t ea, uint32_t size);
static void tv_publish_if_waiting(uint32_t ea, uint32_t size) {
    const uint64_t token = __atomic_load_n(&tv_sleep_token, __ATOMIC_ACQUIRE);
    if (!token) return;
    const uint32_t watched = (uint32_t)(token >> 32);
    if (ea > watched || (uint64_t)ea + size < (uint64_t)watched + 4) return;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (__atomic_load_n(&tv_sleep_token, __ATOMIC_ACQUIRE) == token)
        buzz_gcm_dma_published(ea, size);
}

void gcm_note_spu_put(u32 ea, u32 size)
{
    tv_publish_if_waiting(ea, size);]=])
    tv_replace("static uint64_t buzz_park_token;" [=[static uint64_t buzz_park_token;
// Only an observed change lets the frame thread retry immediately.
// The FIFO walker revalidates the jump and consumes the actual packet.
int tv_park_state(void) {
    if (!__atomic_load_n(&buzz_park_token, __ATOMIC_ACQUIRE) ||
        !TryAcquireSRWLockExclusive(&s_gcm_fifo_lock)) return 0;
    const uint64_t token = __atomic_load_n(&buzz_park_token, __ATOMIC_ACQUIRE);
    int state = 0;
    if (token) state = vm_read32((uint32_t)(token >> 32)) == (uint32_t)token ? 1 : 2;
    ReleaseSRWLockExclusive(&s_gcm_fifo_lock);
    return state;
}
// Pair publication with a recheck. The frame thread is the sole
// owner of tv_sleep_token. The producer only consumes buzz_park_token.
void tv_park_disarm(void) {
    __atomic_store_n(&tv_sleep_token, 0, __ATOMIC_RELEASE);
}
int tv_park_arm(void) {
    // Only opt into selective signalling once the frame thread actually
    // uses this protocol. Other consumers retain unconditional kicks.
    if (!__atomic_load_n(&tv_selective_wake, __ATOMIC_RELAXED))
        __atomic_store_n(&tv_selective_wake, 1, __ATOMIC_RELEASE);
    const uint64_t token = __atomic_load_n(&buzz_park_token, __ATOMIC_ACQUIRE);
    if (!token) return 0;
    __atomic_store_n(&tv_sleep_token, token, __ATOMIC_SEQ_CST);
    if (tv_park_state() != 1 ||
        __atomic_load_n(&buzz_park_token, __ATOMIC_ACQUIRE) != token) {
        tv_park_disarm();
        return 0;
    }
    return 1;
}
static uint32_t tv_park_signals;
uint32_t tv_take_park_signals(void) {
    return __atomic_exchange_n(&tv_park_signals, 0, __ATOMIC_RELAXED);
}]=])
    tv_replace("void buzz_gcm_dma_published(uint32_t ea, uint32_t size) {"
        "static void tv_check_park(uint32_t ea, uint32_t size, int from_dma) {
    // The DMA caller has already fenced the packet. Before registration
    // leave the token intact so the spinning reader sees the new header.
    // A racing registration performs a fenced recheck before sleeping.
    if (from_dma && __atomic_load_n(&tv_selective_wake, __ATOMIC_ACQUIRE) &&
        !__atomic_load_n(&tv_sleep_token, __ATOMIC_SEQ_CST)) return;")
    tv_replace("    buzz_gcm_dma_published(ea,4);" "    tv_check_park(ea,4,0);")
    tv_replace("        SetEvent(s_gcm_kick_ev);
}
static void buzz_gcm_watch_park"
        [=[    {
        // Exclude the consumer's own publication recheck.
        if (from_dma)
            __atomic_fetch_add(&tv_park_signals, 1, __ATOMIC_RELAXED);
        SetEvent(s_gcm_kick_ev);
        if (from_dma && PS3_FT_ON()) {
            const uint64_t stamp = ps3_ft_now();
            ps3_ft_span(104, GetCurrentThreadId(), watched, size, stamp, stamp);
        }
    }
}
void buzz_gcm_dma_published(uint32_t ea, uint32_t size) {
    tv_check_park(ea,size,1);
}
static void buzz_gcm_watch_park]=])
    # A branch into unmapped IO can be a transient word during an in-flight
    # transfer. Only re-read this head, preserving the SDK budget and recovery.
    tv_replace("if (!gcm_io2ea(tgt)) { gcm_fifo_bad_branch(\"JUMP\", tgt, w);"
        [=[if (!gcm_io2ea(tgt)) {
                  for (int probe = 0; probe < 32 && vm_read32(ea) == w; ++probe)
                      YieldProcessor();
                  if (vm_read32(ea) != w) continue;
                  gcm_fifo_bad_branch("JUMP", tgt, w);]=])
    tv_replace("    buzz_fifo_retry=!s_sema_blocked_pass" [=[    if (PS3_FT_ON()) {
        const uint64_t stamp = ps3_ft_now();
        ps3_ft_span(103, s_sema_blocked_pass ? 1 : s_park_pass ? 2 : 0,
                    s_fifo_getoff, put, stamp, stamp);
    }
    buzz_fifo_retry=!s_sema_blocked_pass]=])
    tv_replace("        if (t1 - ft_t0 >= ps3_ft_min_ns())
            ps3_ft_span(PS3_FT_DRAIN" "        ps3_ft_span(PS3_FT_DRAIN")
    file(CONFIGURE OUTPUT "${source}" CONTENT "${body}" @ONLY)
endfunction()
if(QUIZTV_FIFO)
    tv_fifo_trace()
endif()
