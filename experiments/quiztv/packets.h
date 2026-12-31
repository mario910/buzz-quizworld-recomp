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

// 0x36800 reads the mesh record at r29 and fills a private job at r30.
// Validate the spans once. Reservation state can change between stores.
static inline bool tv_descriptor_span(uint32_t src, uint32_t dst) {
    static const bool enabled = [] {
        const char *opt = std::getenv("QUIZTV_FAST_DESCRIPTORS");
        return opt && *opt == '1';
    }();
    if (!enabled || !vm_inline_ok || !vm_store_inline_ok ||
        (g_null_sweep_hi | g_barrier_sync_watch) || (src & 3) || (dst & 7) ||
        src < 0x10000 || dst < 0x10000) return false;
    const uint32_t limit = ppu_vm_size && ppu_vm_size < 0xe0000000u ? ppu_vm_size : 0xe0000000u;
    const uint32_t control = (ppu_hle_inject_base + 0x2000u) >> 12;
    if (uint64_t(src)+0x78 > limit || uint64_t(dst)+0xd8 > limit ||
        (src >> 12) == control || ((src+0x77) >> 12) == control ||
        (dst >> 12) == control || ((dst+0xd7) >> 12) == control) return false;
    static thread_local bool seen;
    if (!seen) {
        seen = true;
        if (std::getenv("QUIZTV_FRAME_PROFILE")) std::fprintf(stderr,"[tv-desc] mesh 36800\n");
    }
    return true;
}

static inline void tv_descriptor_store(uint64_t addr, uint64_t value) {
    const uint32_t ea = uint32_t(addr);
    if (spu_coh_line_reserved(ea)) return vm_write64(addr,value);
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
