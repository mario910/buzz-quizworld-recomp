#include "ppu_recomp.h"
#include "port_extension.h"
#include "../../ps3recomp/libs/network/sceNpTrophy.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <mutex>
#include "../../port/buzzer_input.h"

extern "C" void ps3_hle_register_ctx(uint32_t, const char*, void (*)(ppu_context*));
void buzz_register_virtual_buzzer();
bool buzz_edge_inflate(ppu_context*);
bool buzz_video_queue_push(ppu_context*);
void buzz_register_video_queue();

static void push(ppu_context* ctx) {
    if (buzz_edge_inflate(ctx) || buzz_video_queue_push(ctx)) return;
    std::fprintf(stderr, "[quiztv] unhandled queue at %08X\n", (uint32_t)ctx->lr);
    std::abort();
}

extern "C" unsigned ppu_boot_frames_presented();
extern "C" void buzz_edge_stats(unsigned*, unsigned long long*);
#ifdef _WIN32
void ps3_sampler_start();
#endif

extern "C" void ppu_report_guest_lrs();
static void poll() {
    using namespace std::chrono;
    static auto next = steady_clock::now() + seconds(2);
    if (steady_clock::now() < next) return;
    next = steady_clock::now() + seconds(2);
    if (std::getenv("QUIZTV_THREADS")) ppu_report_guest_lrs();
    unsigned jobs = 0;
    unsigned long long bytes = 0;
    buzz_edge_stats(&jobs, &bytes);
    std::fprintf(stderr, "[quiztv] guest presents=%u inflate jobs=%u bytes=%llu\n",
                 ppu_boot_frames_presented(), jobs, bytes);
}

// This SDK revision writes host-order counts. The guest uses numTrophies
// as its loop bound, so 32 on little-endian hosts becomes 0x20000000.
static void guestWords(uint32_t ea, unsigned count) {
    if (!ea) return;
    for (unsigned i = 0; i < count; ++i) {
        uint32_t value;
        std::memcpy(&value, vm_base + ea + i * 4, sizeof value);
        vm_write32(ea + i * 4, value);
    }
}

static void gameInfo(ppu_context* c) {
    const auto details = uint32_t(c->gpr[5]), data = uint32_t(c->gpr[6]);
    const auto rc = sceNpTrophyGetGameInfo(c->gpr[3], c->gpr[4],
        reinterpret_cast<SceNpTrophyGameDetails*>(uintptr_t(details)),
        reinterpret_cast<SceNpTrophyGameData*>(uintptr_t(data)));
    if (!rc) {
        guestWords(details, 5);
        guestWords(data, 5);
        std::fprintf(stderr, "[quiztv] trophy count=%u\n", details ? vm_read32(details) : 0);
    }
    c->gpr[3] = rc;
}

static void trophyInfo(ppu_context* c) {
    const auto details = uint32_t(c->gpr[6]), data = uint32_t(c->gpr[7]);
    const auto rc = sceNpTrophyGetTrophyInfo(c->gpr[3], c->gpr[4], c->gpr[5],
        reinterpret_cast<SceNpTrophyDetails*>(uintptr_t(details)),
        reinterpret_cast<SceNpTrophyData*>(uintptr_t(data)));
    if (!rc) {
        guestWords(details, 2);
        if (data) {
            uint64_t stamp;
            std::memcpy(&stamp, vm_base + data, sizeof stamp);
            vm_write64(data, stamp);
            guestWords(data + 8, 1);
        }
    }
    c->gpr[3] = rc;
}

#ifdef QUIZTV_FIFO
extern "C" void (*g_spu_put_notify)(uint32_t, uint32_t);
extern "C" void spurs_command_dma_written(uint32_t, uint32_t);
#endif

static void start(const char*) {
#ifdef QUIZTV_FIFO
    // The SDK installs the DMA observer on the first native-ABI JTS.
    // Quiz TV uses the other chain ABI, so install it before guest startup.
    // The observer orders the PUT before checking the RSX self-jump token.
    const char* wake = std::getenv("BUZZ_RSX_PARK_WAKE");
    const char* dma = std::getenv("QUIZTV_DMA_WAKE");
    if (dma && !std::strcmp(dma, "1") && !g_spu_put_notify && (!wake || wake[0] != '0')) {
        g_spu_put_notify = spurs_command_dma_written;
        std::fprintf(stderr, "[quiztv-sync] DMA observer installed\n");
    }
#endif
    ps3_hle_register_ctx(0x49D18217u, "Quiz TV trophy counts", gameInfo);
    ps3_hle_register_ctx(0xFCE6D30Au, "Quiz TV trophy details", trophyInfo);
#ifdef _WIN32
    ps3_sampler_start();
#endif
    buzz_register_virtual_buzzer();
    buzz_register_video_queue();
    ps3_hle_register_ctx(0x8A85674Du, "Quiz TV LFQueue", push);
}

static const PortExtensionCallbacks hooks{nullptr, start, poll, nullptr};
static const int registered = port_extension_register(&hooks);

namespace {
std::mutex inputLock;
buzz_input::Router router(120);
uint64_t held = 0;
uint64_t ticks() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
}
void buzz_input_init() {}
void buzz_input_key(uint32_t key, int down) {
    std::lock_guard lock(inputLock);
    if (!key) {
        held = 0;
        router.release(buzz_input::keyboard, true);
        return;
    }
    static const auto config = buzz_input::defaults();
    for (unsigned p = 0; p < buzz_input_players(); ++p)
        for (unsigned b = 0; b < buzz_input::button_count; ++b)
            if (config.keys[p][b] == key) {
                const auto bit = buzz_input::bits(p, uint8_t(1u << b));
                if (down) held |= bit;
                else held &= ~bit;
            }
    router.state(buzz_input::keyboard, held, ticks());
}
uint64_t buzz_input_poll(uint64_t pulses) {
    std::lock_guard lock(inputLock);
    auto now = ticks();
    router.pulse(buzz_input::script, pulses, now);
    return router.sample(now);
}
unsigned buzz_input_players() { return 4; }
void buzz_input_lights(unsigned, uint8_t) {}
