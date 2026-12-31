#pragma once
#include <cstdlib>
#include <cstdio>
#include "spu_coh_bitmap.h"
#include "spurs_command_wait.h"

extern "C" {
extern int vm_store_inline_ok;
extern uint32_t g_null_sweep_hi, g_barrier_sync_watch;
extern volatile uint32_t g_ppu_wake_ea[2];
void ps3_wake_address_hle(uint32_t);
}

static inline bool tv_packets_enabled() {
    static const bool enabled = [] {
        const char *opt = std::getenv("QUIZTV_PACKETS");
        return !opt || *opt != '0';
    }();
    return enabled;
}

// Never inline MMIO, misaligned stores, watched/reserved lines or control PUT.
// Keep the original write order, including the final cursor update.
static inline bool tv_plain_store(uint32_t ea, unsigned width) {
    return vm_store_inline_ok && ea >= 0x10000 && ea < 0xe0000000 &&
        !(ea & (width-1)) && !(g_null_sweep_hi | g_barrier_sync_watch) &&
        (!ppu_vm_size || uint64_t(ea)+width <= ppu_vm_size) &&
        (ea >> 12) != ((ppu_hle_inject_base + 0x2000u) >> 12) &&
        !spu_coh_line_reserved(ea);
}

static inline void tv_store32(uint64_t addr, uint32_t value) {
    const uint32_t ea = uint32_t(addr);
    if (!tv_plain_store(ea, 4)) return vm_write32(addr, value);
    VM_RAW_ST(uint32_t, ea, __builtin_bswap32(value));
    if (ea == g_ppu_wake_ea[0] || ea == g_ppu_wake_ea[1])
        ps3_wake_address_hle(ea);
}

static inline void tv_store64(uint64_t addr, uint64_t value) {
    const uint32_t ea = uint32_t(addr);
    if (!tv_plain_store(ea, 8)) return vm_write64(addr, value);
    VM_RAW_ST(uint64_t, ea, __builtin_bswap64(value));
    spurs_command_notify64(ea);
}

#define TV_PACKET_HIT(name) do { \
    static thread_local bool seen; \
    if (!seen) { \
        seen = true; \
        if (std::getenv("QUIZTV_FRAME_PROFILE")) std::fprintf(stderr, "[tv-ppu] " #name "\n"); \
    } \
} while (0)
