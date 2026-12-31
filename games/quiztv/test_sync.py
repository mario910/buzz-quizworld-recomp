"""Exercise the generated Quiz TV guard and geometry scheduling checks."""
import argparse
import os
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

HARNESS = r"""
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define CELL_OK 0
typedef struct {
    int running, restart, shutdown_requested, at_stop;
    uint64_t stop_command;
    unsigned resume_pc, entry_ea;
} Chain;
static Chain s_jobchains[2];
static int native, locked;
static uint64_t memory[64];
static int jc_native_abi_enabled(void) { return native; }
static uint64_t vm_read64(unsigned ea) { assert(locked); return memory[ea / 8]; }
#define ReleaseSRWLockExclusive(ptr) do { assert(locked); locked = 0; } while (0)
static int run(int i) {
    locked = 1;
    CHECK_IDLE
    return 1;
}

typedef uint64_t u64;
typedef uint32_t u32;
#define SPURS_JOB_TLS _Thread_local
#define SPU_LS_SIZE 262144
static unsigned char vm_base[2048];
static u32 vm_read32(unsigned ea) { return (u32)vm_read64(ea); }
static int spu_workload_job_image(const unsigned char* ea, unsigned bytes) {
    return bytes == 256 ? *ea : -1;
}

static int plan(int image, u64 extra, const char* selected) {
    const u32 first=0, stride=64, count=3, workers=4;
    const u64 raw=vm_read64(first);
    const u32 size_qw=vm_read32(first+8)>>16;
    CHECK_LIST
    return 1;
}

static void test_lists(void) {
    locked=1;
    const u64 extra=1ull<<39;
    memory[1]=memory[9]=memory[17]=16<<16;
    memory[0]=memory[16]=128;
    memory[8]=256;
    vm_base[128]=34;
    vm_base[256]=39;
    // Extra pool images only qualify when every job has the same binary.
    const u64 allow=extra|(1ull<<32)|(1ull<<36)|(1ull<<37);
    const int images[]={32,36,37};
    for (unsigned i=0; i<3; ++i) {
        vm_base[128]=images[i];
        memory[8]=128;
        assert(plan(images[i],allow,"34"));
        memory[8]=256;
        assert(!plan(images[i],allow,"34"));
    }
    vm_base[128]=34;
    const char* mode = getenv("QUIZTV_MIXED_GEOMETRY");
    if (!mode || strcmp(mode, "1")) {
        assert(!plan(34,extra,"34"));
        memory[8]=128;
        assert(plan(34,extra,"34"));
        return;
    }
    assert(plan(34,extra,"34"));
    assert(!plan(34,0,"34"));
    assert(!plan(34,extra,"39"));
    vm_base[128]=39;
    vm_base[256]=34;
    assert(plan(39,extra,"34"));
    vm_base[256]=36;
    assert(!plan(39,extra,"34"));
    vm_base[256]=34;
    memory[9]=0;
    assert(!plan(39,extra,"34"));
    memory[9]=16<<16;
    memory[8]=257;
    assert(!plan(39,extra,"34"));
    memory[8]=0x100000000ull+256;
    assert(!plan(39,extra,"34"));
    memory[8]=256;
    memory[16]=384;
    assert(!plan(39,extra,"34"));
    memory[8]=memory[16]=128;
    assert(plan(39,extra,"34"));
}

int main(void) {
    test_lists();
    for (unsigned i=0; i<2; ++i) {
        Chain *c = &s_jobchains[i];
        *c = (Chain){0,0,0,1,127,80+i*128,8+i*128};
        uint64_t *entry = &memory[c->entry_ea/8];
        uint64_t *tail = &memory[c->resume_pc/8];
        *entry = 0x4000 + i*128 + 15;
        *tail = 127;
        /* A late Run must not consume the next guard credit. */
        assert(run(i)==0 && !locked);
        *tail = 0x1000;
        assert(run(i)==1 && locked);
        *tail = 127;
        c->running=1; assert(run(i)==1);
        c->running=0; c->restart=1; assert(run(i)==1);
        c->restart=0; c->shutdown_requested=1; assert(run(i)==1);
        c->shutdown_requested=0; native=1; assert(run(i)==1);
        native=0; c->at_stop=0; assert(run(i)==1);
        c->at_stop=1; *entry=0x1000; assert(run(i)==1);
    }
}
"""


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    args = parser.parse_args()
    source = (args.build / "quiztv_cellSpurs.c").read_text()
    start = source.index("/* The state lock protects idle -> running.")
    stop = source.index("/* A busy walker", start)
    begin = source.index("/* Quiz TV mixed geometry list */")
    end = source.index("/* End mixed geometry list */", begin)
    code = HARNESS.replace("CHECK_IDLE", source[start:stop]).replace("CHECK_LIST", source[begin:end])
    with TemporaryDirectory() as work:
        (Path(work) / "check.c").write_text(code)
        subprocess.run(["clang-cl", "/nologo", "/std:c17", "/D_CRT_SECURE_NO_WARNINGS", "check.c"], cwd=work, check=True)
        for value in (None, "0", "1"):
            env = os.environ.copy()
            env.pop("QUIZTV_MIXED_GEOMETRY", None)
            if value:
                env["QUIZTV_MIXED_GEOMETRY"] = value
            subprocess.run([Path(work) / "check.exe"], cwd=work, env=env, check=True)
