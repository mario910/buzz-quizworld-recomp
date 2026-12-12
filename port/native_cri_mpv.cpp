// Native picture decode for the CRI Sofdec MPEG task (SPU image 8 in the EU
// and US 1.00 executables, LS function 0x36D0; 0x3700 in 1.02), generated as
// a wrapper by tools/codegen/generate-video-idct.py.
//
// The lifted task loop calls the entry with r3 = the picture command EA. For a
// decode command (word 0 == 2) the original fetches the stream headers, then
// claims slices one at a time with an atomic fetch_add on the work area's
// counter (GETLLAR/PUTLLC), decodes each slice and PUTs the rows into the
// output frame. Nothing else it does is visible outside the SPU: the task loop
// reads none of its LS state afterwards.
//
// BUZZ_CRI_MPV selects:
//   0  original lifted decoder
//   1  native decoder (claims slices the same way, writes the frame directly)
//   2  compare: native into a shadow frame, then the original; log PSNR/time
// Anything the native side does not recognise runs the original.
#include "native_cri_mpv.h"
#include "spu_context.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#ifndef BUZZ_CRI_MPV_DEFAULT
#define BUZZ_CRI_MPV_DEFAULT 0
#endif

extern "C" {
extern uint8_t* vm_base;
void spu_lockline_lock(void);
void spu_lockline_unlock(void);
int spu_coh_is_reserved(uint32_t addr);
void spu_coh_notify_write_except(uint32_t ea, const void* self);
void spu_drain_call(spu_context* ctx, uint32_t return_pc);
void spu_wrch(spu_context* ctx, uint32_t channel, u128 value);
u128 spu_rdch(spu_context* ctx, uint32_t channel);
}

namespace {

int mode()
{
    static const int m = [] {
        const char* s = std::getenv("BUZZ_CRI_MPV");
        const int v = s ? std::atoi(s) : BUZZ_CRI_MPV_DEFAULT;
        std::fprintf(stderr, "[cri-mpv] mode %d (%s)\n", v, v == 1 ? "native" : v == 2 ? "compare" : "original");
        return v;
    }();
    return m;
}

const cri_mpv::Tables* tables()
{
    static const cri_mpv::Tables* t = [] {
        auto* p = new cri_mpv::Tables;
        p->build();
        return p;
    }();
    return t;
}

struct GuestMem {
    uint8_t* vm;
    uint8_t r8(uint32_t ea) const { return vm[ea]; }
    void w(uint32_t ea, const uint8_t* s, uint32_t n) { std::memcpy(vm + ea, s, n); }
};

// Reads from guest memory; frame writes land in a host buffer.
struct ShadowMem {
    uint8_t* vm;
    uint32_t base = 0;
    std::vector<uint8_t>* frame;
    uint8_t r8(uint32_t ea) const { return vm[ea]; }
    void w(uint32_t ea, const uint8_t* s, uint32_t n)
    {
        const uint32_t off = ea - base;
        if (off < frame->size() && n <= frame->size() - off) std::memcpy(frame->data() + off, s, n);
    }
};

// fetch_add(+1) on a big-endian word, as one lock-line transaction.
uint32_t claim(spu_context* ctx, uint32_t ea)
{
    spu_lockline_lock();
    uint8_t* p = vm_base + ea;
    const uint32_t old = cri_mpv::be32(p);
    const uint32_t next = old + 1;
    p[0] = (uint8_t)(next >> 24); p[1] = (uint8_t)(next >> 16); p[2] = (uint8_t)(next >> 8); p[3] = (uint8_t)next;
    if (spu_coh_is_reserved(ea)) spu_coh_notify_write_except(ea & ~127u, ctx);
    spu_lockline_unlock();
    return old;
}

u128 splat(uint32_t x) { u128 v; v._u32[0] = v._u32[1] = v._u32[2] = v._u32[3] = x; return v; }

// What the original does before it dispatches on the command: two LS stores,
// then a real MFC GET of the 80-byte command into LS 0x29A80 (tag 0, waited
// on). The GET must go through the MFC: the runtime's repeated-transfer
// detector watches each SPU thread's DMA, and with the picture decoded
// natively the task's only other transfers are its identical context GET and
// PUT. Without this one the detector first throttles the task (1 ms per
// transfer) and after 30 s halts it, and the game then waits forever on the
// task's event flag (seen as a hang when a round starts).
//
// The 1.02 executable (and its four regional updates) carries the same task
// relinked: picture entry LS 0x3700 instead of 0x36D0 and these four LS data
// addresses moved. Code and guest-memory formats are the same.
struct Layout { uint32_t argSave, pointerSlot, pointerValue, command; };
constexpr Layout layouts[] = {
    {0x32B10, 0x29A00, 0x285D0, 0x29A80},  // 0: EU/US 1.00, image at 0x80A080
    {0x32420, 0x29180, 0x27C70, 0x29200},  // 1: 1.02, image at 0x7F1E80
};

void fetch_command(spu_context* ctx, uint32_t commandEa, const Layout& l)
{
    spu_ls_write128(ctx, l.argSave, ctx->gpr[5]);
    spu_ls_write128(ctx, l.pointerSlot, splat(l.pointerValue));
    spu_wrch(ctx, MFC_LSA, splat(l.command));
    spu_wrch(ctx, MFC_EAH, splat(0));
    spu_wrch(ctx, MFC_EAL, splat(commandEa));
    spu_wrch(ctx, MFC_Size, splat(80));
    spu_wrch(ctx, MFC_TagID, splat(0));
    spu_wrch(ctx, MFC_Cmd, splat(MFC_GET_CMD));
    spu_wrch(ctx, MFC_WrTagMask, splat(1));
    spu_wrch(ctx, MFC_WrTagUpdate, splat(2));  // all tags in the mask
    (void)spu_rdch(ctx, MFC_RdTagStat);
}

using Clock = std::chrono::steady_clock;
double us_since(Clock::time_point t) { return std::chrono::duration<double, std::micro>(Clock::now() - t).count(); }

struct Totals {
    std::mutex lock;
    unsigned pictures = 0, refused = 0, errors = 0, typeCount[4] = {};
    double nativeUs = 0, referenceUs = 0, psnrSum[4] = {}, worst = 99;
    int maxDiff = 0;
} totals;

void report_locked()
{
    if (mode() == 2)
        std::fprintf(stderr, "[cri-mpv] %u pictures (I %u P %u B %u), refused %u, slice errors %u | PSNR mean I %.1f P %.1f B %.1f worst %.1f max diff %d | native %.0f us, original %.0f us per picture\n",
                     totals.pictures, totals.typeCount[1], totals.typeCount[2], totals.typeCount[3], totals.refused, totals.errors,
                     totals.typeCount[1] ? totals.psnrSum[1] / totals.typeCount[1] : 0.0, totals.typeCount[2] ? totals.psnrSum[2] / totals.typeCount[2] : 0.0,
                     totals.typeCount[3] ? totals.psnrSum[3] / totals.typeCount[3] : 0.0, totals.worst, totals.maxDiff,
                     totals.pictures ? totals.nativeUs / totals.pictures : 0.0, totals.pictures ? totals.referenceUs / totals.pictures : 0.0);
    else
        std::fprintf(stderr, "[cri-mpv] %u pictures native, refused %u, slice errors %u, %.0f us per picture\n",
                     totals.pictures, totals.refused, totals.errors, totals.pictures ? totals.nativeUs / totals.pictures : 0.0);
}

template<class D> void log_refusal(const D& d, uint32_t commandEa)
{
    static std::atomic<unsigned> logged{0};
    if (logged.fetch_add(1) >= 8) return;
    std::fprintf(stderr, "[cri-mpv] command %08X not handled natively (check at native_cri_mpv.h:%d; work area %08X, slices %u)\n",
                 commandEa, d.refused, d.workArea, d.sliceCount);
}

void count(unsigned pictures, unsigned refused, unsigned errors, int type, double nativeUs)
{
    std::lock_guard<std::mutex> g(totals.lock);
    totals.pictures += pictures; totals.refused += refused; totals.errors += errors; totals.nativeUs += nativeUs;
    if (pictures && type > 0 && type < 4) totals.typeCount[type]++;
    const unsigned n = totals.pictures + totals.refused;
    if (mode() == 1 && n && (n <= 2 || n % 600 == 0)) report_locked();
}

bool native_picture(spu_context* ctx, uint32_t commandEa, const Layout& layout)
{
    const auto t0 = Clock::now();
    GuestMem mem{vm_base};
    cri_mpv::Decoder<GuestMem> d;
    d.tab = tables(); d.mem = &mem;
    if (!d.prepare(commandEa)) { log_refusal(d, commandEa); count(0, 1, 0, 0, 0); return false; }
    fetch_command(ctx, commandEa, layout);
    for (;;) {
        const uint32_t i = claim(ctx, d.workArea + 0x80);
        if (i >= d.sliceCount) break;
        const auto sd = d.sliceDescriptor(i);
        if (!d.slice(sd.ea, sd.avail, sd.ea2, sd.avail2)) ++d.stats.errors;
    }
    std::atomic_thread_fence(std::memory_order_release);
    count(1, 0, d.stats.errors, d.pic.type, us_since(t0));
    return true;
}

bool compare_picture(spu_context* ctx, uint32_t commandEa, void (*reference)(spu_context*))
{
    static thread_local std::vector<uint8_t> frame;
    ShadowMem mem{vm_base, 0, &frame};
    cri_mpv::Decoder<ShadowMem> d;
    d.tab = tables(); d.mem = &mem;
    const auto t0 = Clock::now();
    if (!d.prepare(commandEa)) { log_refusal(d, commandEa); count(0, 1, 0, 0, 0); return false; }
    const uint32_t chromaBytes = (uint32_t)(d.chromaPitch * d.lumaRows / 2);
    frame.assign(d.out.v - d.out.y + chromaBytes, 0);
    mem.base = d.out.y;
    for (uint32_t i = 0; i < d.sliceCount; ++i) {
        const auto sd = d.sliceDescriptor(i);
        if (!d.slice(sd.ea, sd.avail, sd.ea2, sd.avail2)) ++d.stats.errors;
    }
    const double nativeUs = us_since(t0);
    // The original, to completion (it returns to the caller's link).
    const uint32_t link = ctx->gpr[0]._u32[0];
    const auto t1 = Clock::now();
    reference(ctx);
    spu_drain_call(ctx, link);
    const double referenceUs = us_since(t1);
    // Compare the visible picture area of the three planes.
    const int w = d.mbWidth * 16, h = d.mbHeight * 16;
    double se = 0; uint64_t n = 0; int maxDiff = 0;
    auto plane = [&](uint32_t offset, int pitch, int pw, int ph) {
        for (int y = 0; y < ph; ++y)
            for (int x = 0; x < pw; ++x) {
                const uint32_t o = offset + (uint32_t)(y * pitch + x);
                const int diff = (int)frame[o] - (int)vm_base[d.out.y + o];
                se += diff * diff; ++n;
                if (std::abs(diff) > maxDiff) maxDiff = std::abs(diff);
            }
    };
    plane(0, d.lumaPitch, w, h);
    plane(d.out.u - d.out.y, d.chromaPitch, w / 2, h / 2);
    plane(d.out.v - d.out.y, d.chromaPitch, w / 2, h / 2);
    const double psnr = se ? 10 * std::log10(255.0 * 255.0 * (double)n / se) : 99;
    std::lock_guard<std::mutex> g(totals.lock);
    totals.pictures++; totals.errors += d.stats.errors;
    totals.nativeUs += nativeUs; totals.referenceUs += referenceUs;
    if (d.pic.type > 0 && d.pic.type < 4) { totals.typeCount[d.pic.type]++; totals.psnrSum[d.pic.type] += psnr; }
    if (psnr < totals.worst) totals.worst = psnr;
    if (maxDiff > totals.maxDiff) totals.maxDiff = maxDiff;
    if (psnr < 30 || d.stats.errors)
        std::fprintf(stderr, "[cri-mpv] picture %u type %d PSNR %.1f max diff %d slice errors %u (fail line %d mb %d)\n",
                     totals.pictures, d.pic.type, psnr, maxDiff, d.stats.errors, d.fail, d.failMb);
    if (totals.pictures <= 2 || totals.pictures % 300 == 0) report_locked();
    return true;
}

}  // namespace

// Returns nonzero when the call was handled (the caller then returns to the
// link register); zero runs the original.
extern "C" int buzz_cri_mpv_picture(spu_context* ctx, void (*reference)(spu_context*), int layout)
{
    const int m = mode();
    if (m != 1 && m != 2) return 0;
    if (layout < 0 || layout >= (int)(sizeof layouts / sizeof layouts[0])) return 0;
    // r3 = the task context's quadword {EAH, EAL, ...}: the command's 64-bit EA.
    if (ctx->gpr[3]._u32[0] != 0) return 0;
    const uint32_t commandEa = ctx->gpr[3]._u32[1];
    if (!vm_base || commandEa < 0x10000u || commandEa > 0xFFFFFF00u || cri_mpv::be32(vm_base + commandEa) != 2) return 0;
    return m == 1 ? native_picture(ctx, commandEa, layouts[layout]) : compare_picture(ctx, commandEa, reference);
}
