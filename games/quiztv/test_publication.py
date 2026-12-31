"""Exercise the actual generated FIFO/PUT handshake with a mock guest word."""
from pathlib import Path
import subprocess
import sys
import tempfile

HEAD = r"""
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include "publish.h"
_Thread_local int tv_host_lane;
#define PS3_FT_ON() 0
#define ps3_ft_now() 0
#define ps3_ft_span(...) ((void)0)
static int busy, signals, reads;
static uint32_t address, word;
#define TryAcquireSRWLockExclusive(lock) (!busy)
#define ReleaseSRWLockExclusive(lock) ((void)0)
#define SetEvent(event) (++signals)
static int s_gcm_kick_ev = 1;
static uint32_t vm_read32(uint32_t ea) {
    assert(ea == address);
    ++reads;
    return word;
}
"""

MAIN = r"""
static void check(uint32_t ea) {
    const uint32_t jump = 0x20000000u | (ea & 0x1ffffffcu);
    address = ea;
    word = jump;
    signals = 0;
    assert(!tv_park_arm());
    buzz_gcm_watch_park(ea, jump);
    busy = 1;
    assert(!tv_park_arm() && !tv_sleep_token);
    busy = 0;
    assert(tv_park_arm());
    reads = 0;
    tv_publish_if_waiting(ea, 3);
    tv_publish_if_waiting(ea+1, 4);
    tv_publish_if_waiting(ea-16, 16);
    assert(!reads && !signals);
    tv_publish_if_waiting(ea, 4);
    assert(reads == 1 && !signals);
    word = 0;
    tv_publish_if_waiting(ea-12, 16);
    tv_publish_if_waiting(ea, 4);
    assert(signals == 1 && tv_take_park_signals() == 1);
    assert(!buzz_park_token);
    tv_park_disarm();

    // Publication before registration is recovered by the second read.
    word = jump;
    buzz_gcm_watch_park(ea, jump);
    word = 0;
    tv_publish_if_waiting(ea, 4);
    assert(!tv_park_arm() && !tv_sleep_token && signals == 1);
    assert(tv_park_state() == 2);

    // Timeouts and stale notifications cannot advance a new FIFO head.
    word = jump;
    buzz_gcm_watch_park(ea, jump);
    assert(tv_park_arm());
    tv_park_disarm();
    word = 0;
    tv_publish_if_waiting(ea, 4);
    assert(signals == 1 && !tv_take_park_signals());
    buzz_park_token = 0;
}

static void check_blocks(void) {
    _Alignas(16) uint8_t src[16384], dst[16384];
    for (unsigned i=0;i<sizeof src;++i) src[i]=(uint8_t)(i*19+5);
    for (unsigned size=16;size<=sizeof src;size+=16) {
        for (int legacy=0;legacy<2;legacy++) {
            uint32_t header=__builtin_bswap32(legacy?0x2050eff0u:0x0050eff1u);
            memset(dst,0,sizeof dst);
            memcpy(dst,&header,4);
            assert(!tv_publish_block(32,0x7680eff0,dst,src,size));
            assert(!tv_publish_block(34,0x7680eff4,dst,src,size));
            assert(!tv_publish_block(39,0x7680eff0,dst,src,8));
            assert(memcmp(dst,&header,4)==0);
            assert(tv_publish_block(legacy?34:39,0x7680eff0,dst,src,size));
            assert(!memcmp(dst,src,size));
            if (size<sizeof dst) assert(!dst[size]);
        }
    }
}

int main(void) {
    check_blocks();
    tv_host_lane = 1;
    check_blocks();
    check(0x76801234);
    check(0xfffffffc);
    puts("RSX publication checks passed");
}
"""


def main(build):
    text = (build / "buzz_gcm_methods.c").read_text()
    begin = text.index("static uint64_t tv_sleep_token;")
    end = text.index("void gcm_note_spu_put(", begin)
    start = text.index("static uint64_t buzz_park_token;")
    stop = text.index("void* cellGcm_fifo_kick_event(", start)
    with tempfile.TemporaryDirectory() as work:
        Path(work, "test.c").write_text(HEAD + text[begin:end] + text[start:stop] + MAIN)
        subprocess.run(["clang-cl", "/nologo", "/O2", "/UNDEBUG", "/std:c17",
                        "/D_CRT_SECURE_NO_WARNINGS", "/I"+str(Path(__file__).resolve().parent), "test.c"],
                       cwd=work, check=True)
        subprocess.run([Path(work, "test.exe")], cwd=work, check=True)


if __name__ == "__main__":
    main(Path(sys.argv[1]))
