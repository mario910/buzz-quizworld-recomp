# Add publication points to the SDK timeline. The stock drain span omits
# short attempts, which matter when measuring latency from PUT to GET.
function(tv_fifo_trace)
    set(source "${method_output}")
    file(READ "${source}" body)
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
static uint32_t tv_park_signals;
uint32_t tv_take_park_signals(void) {
    return __atomic_exchange_n(&tv_park_signals, 0, __ATOMIC_RELAXED);
}]=])
    tv_replace("void buzz_gcm_dma_published(uint32_t ea, uint32_t size) {"
        "static void tv_check_park(uint32_t ea, uint32_t size, int from_dma) {")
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
