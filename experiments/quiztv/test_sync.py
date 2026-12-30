"""Exercise the actual guarded Run path emitted by the Quiz TV adapter."""
import argparse
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

HARNESS = r"""
#include <assert.h>
#include <stdio.h>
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

int main(void) {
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
    with TemporaryDirectory() as work:
        (Path(work) / "check.c").write_text(HARNESS.replace("CHECK_IDLE", source[start:stop]))
        subprocess.run(["clang-cl", "/nologo", "/std:c17", "check.c"], cwd=work, check=True)
        subprocess.run([Path(work) / "check.exe"], cwd=work, check=True)
