"""Compare extracted packet builders against the supplied, reviewed PPU lift."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from packets import UNITS, eligible, extract, packet

HERE = Path(__file__).resolve().parent
HEAD = r"""
#include <cstring>
#include <cassert>
#include <random>
#define PPU_NO_INLINE_LOADS
#include "ppu_recomp.h"
#include "packets.h"
static uint8_t seed[131072], ref[sizeof seed], fast[sizeof seed];
static unsigned slow, wakes, commands;
extern "C" {
uint8_t *vm_base;
uint32_t ppu_vm_size = sizeof seed, ppu_hle_inject_base = 0x19000;
uint32_t g_null_sweep_hi, g_barrier_sync_watch;
volatile uint32_t g_ppu_wake_ea[2];
int vm_store_inline_ok = 1;
int vm_inline_ok = 1;
uint64_t g_spurs_command_wait_lines;
void spurs_command_written(uint32_t) { ++commands; }
void ps3_wake_address_hle(uint32_t) { ++wakes; }
uint8_t vm_read8(uint64_t a) { return vm_base[a % sizeof seed]; }
uint16_t vm_read16(uint64_t a) { return (vm_read8(a)<<8) | vm_read8(a+1); }
uint32_t vm_read32(uint64_t a) { return (uint32_t(vm_read16(a))<<16) | vm_read16(a+2); }
uint64_t vm_read64(uint64_t a) { return (uint64_t(vm_read32(a))<<32) | vm_read32(a+4); }
void vm_write32(uint64_t a, uint32_t x) {
    ++slow;
    for (unsigned i=0;i<4;i++) vm_base[(a+i)%sizeof seed] = uint8_t(x>>(24-8*i));
}
void vm_write64(uint64_t a, uint64_t x) {
    vm_write32(a,x>>32);
    vm_write32(a+4,x);
}
}
"""
MAIN = r"""
int main() {
    _putenv_s("QUIZTV_FAST_DESCRIPTORS", "1");
    vm_base=fast;
    static unsigned char bits[sizeof seed/1024];
    g_spu_coh_bits=bits;
    constexpr uint32_t ea=0x11000;
    assert(tv_descriptor_span(ea, ea+0x100));
    assert(!tv_descriptor_span(ea+1,ea));
    assert(!tv_descriptor_span(ea,ea+4));
    assert(!tv_descriptor_span(ea,0x1af80));
    assert(!tv_descriptor_span(0x1afc0,ea));
    assert(!tv_descriptor_span(ea,0x1ff80));
    assert(tv_plain_store(ea,8));
    bits[ea>>10]=1;
    tv_store32(ea,9);
    assert(slow==1);
    bits[ea>>10]=0;
    for (uint32_t address : {0u,ea+1,0x1b000u,0x20000u,0xe0000000u})
        assert(!tv_plain_store(address,4));
    vm_store_inline_ok=0;
    assert(!tv_plain_store(ea,4));
    vm_store_inline_ok=1;
    g_barrier_sync_watch=ea;
    assert(!tv_plain_store(ea,4));
    g_barrier_sync_watch=0;
    g_ppu_wake_ea[1]=ea;
    g_spurs_command_wait_lines=spurs_command_line_bit(ea);
    tv_store32(ea,42);
    tv_store64(ea,88);
    assert(wakes==1 && commands==1 && slow==1 && vm_read64(ea)==88);
    std::mt19937 rng(1701);
    unsigned count=0;
    for (auto pair : cases) for (unsigned pass=0; pass<32; ++pass) {
        ppu_context a{}, b{};
        for (auto &r:a.gpr) r=(uint64_t(rng())<<32) |
            (0x10000 + (pass==0 ? 0 : (rng()&0x7ff8)) + (pass==1));
        b=a;
        if (!(count%32)) for (auto &x:seed) x=uint8_t(rng());
        memcpy(ref,seed,sizeof seed);
        memcpy(fast,seed,sizeof seed);
        vm_base=ref; pair.reference(&a);
        vm_base=fast; pair.native(&b);
        if (memcmp(a.gpr,b.gpr,sizeof(a.gpr)) || memcmp(ref,fast,sizeof ref)) {
            fprintf(stderr,"Mismatch %s pass %u\n",pair.name,pass);
            return 1;
        }
        ++count;
    }
    printf("%u packet cases matched\n",count);
}
"""


def main(ppu):
    for line in ["    ctx->lr = 2;", "    vm_write32(ctx->lr, 0);",
                 "    ctx->gpr[0] = callback();", "    goto loc_0000;", "    ppu_sync();"]:
        assert not eligible(line)
    helpers, bodies, cases = [], [], []
    for unit in UNITS:
        src = (ppu / f"ppu_recomp_{unit}.cpp").read_text()
        _, blocks = extract(src, unit)
        if not helpers:
            for name in ("rlw64", "rotl64", "mask64", "rldicl", "rldicr"):
                helpers.append(re.search(r"static inline uint64_t ppc_"+name+r"\(.*?\n}", src, re.S)[0])
        for name, block in blocks.items():
            bodies.append(packet(block, name))
            bodies.append(f"static void ref_{name}(ppu_context *ctx) {{\n{block}\n}}")
            cases.append(f'{{"{name}", ref_{name}, {name}}},')
    table = "struct Case { const char *name; void (*reference)(ppu_context*), (*native)(ppu_context*); } cases[]={"
    with tempfile.TemporaryDirectory() as work:
        Path(work, "test.cpp").write_text("\n".join([HEAD, *helpers, *bodies, table, *cases, "};", MAIN]))
        subprocess.run(["clang-cl", "/nologo", "/O2", "/UNDEBUG", "/std:c++20", "/EHsc",
                        "/I"+str(ppu), "/I"+str(HERE), "/I"+str(HERE.parents[1]/"ps3recomp/runtime/spu"),
                        "test.cpp"], cwd=work, check=True)
        subprocess.run([Path(work, "test.exe")], cwd=work, check=True)


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())
