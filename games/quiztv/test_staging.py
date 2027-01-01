"""Exercise the actual staged DMA loops and present fence transitions without a disc."""
import argparse
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

HARNESS = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
#include "publish.h"
_Thread_local int tv_host_lane;
#define SPU_LS_SIZE 262144u
#define SPU_LS_MASK (SPU_LS_SIZE-1)
#define JH_SIZE 48
#define ALIGN1024(x) (((x)+1023u)&~1023u)
#define LAZY_ZERO_LOOKAHEAD 256u
int tv_geometry_driver;
static uint8_t guest[0x11000], old_ls[SPU_LS_SIZE], new_ls[SPU_LS_SIZE];
static uint8_t *vm_base=guest;
static uint64_t list[32];
static unsigned job_desc_size=256;
static uint64_t g64(unsigned ea) { return list[(ea-JH_SIZE)/8]; }
static int spurs_job_lazy_zero_image(int id) { return 0; }
static void spurs_job_set_lazy_zero(uint8_t *ls,unsigned a,unsigned b) { abort(); }
static unsigned end=0x20000;
static int stage(int image_id,unsigned n_dma,uint8_t *ls) {
    unsigned size_bin=0xeb40, io_ls=0xec00, p=end, ls_zero=1;
    unsigned zero_lo=SPU_LS_SIZE, zero_hi=SPU_LS_SIZE, n_cache=0, job_ea=0;
    STAGING
    return tv_pack;
}
static struct {
    int present_inflight, tv_defer, present_readback, dump_once_inflight, windowed, swapchain;
    int device, present_fence;
} s_vk;
static int waits, presents;
#define VK_LOG(...) ((void)0)
#define vk_perf_now() 0
#define vk_perf_add(...) ((void)0)
#define pvkWaitForFences(...) (++waits)
static void finish(int allow_defer) {
    FINISH
    ++presents;
}
#define MFC_GET_CMD 0x40
#define MFC_GETF_CMD 0x42
#define MFC_PUT_CMD 0x20
#define MFC_PUTF_CMD 0x22
#define MFC_MAX_DMA_SIZE 16384
typedef struct { uint8_t *ls; int image_id; } spu_context;
static int locked, reserved, notified, wake, lean=1;
int g_cri_video_dma, g_spu_ls_watch_n;
uint32_t g_barrier_sync_watch;
volatile uint32_t g_ppu_wake_ea[2]={0x10010,0x10020};
volatile long g_ppu_wake_count_dma;
void (*g_spu_put_hook)(uint32_t,uint32_t);
void (*g_spu_put_notify)(uint32_t,uint32_t);
void (*g_spu_dma_observer)(spu_context*,uint32_t,uint32_t,uint32_t,uint32_t,const void*);
#define _InterlockedIncrement(p) (++*(p))
#define WakeByAddressAll(p) do { assert((p)==vm_base+0x10010); ++wake; } while(0)
#define mfc_get_bytes(c,l,e,s) memcpy((c)->ls+(l),vm_base+(e),s)
#define mfc_lean_copy memcpy
#define mfc_do_transfer_full(...) 99
#define mfc_lean_enabled() lean
#define mfc_ea_range_committed(e,n) ((e)+(n)<=sizeof(guest))
#define spu_ls_watch_list(p) (*(p)=g_spu_ls_watch_n)
#define spu_coh_span_reserved(a,b) reserved
#define spu_coh_is_reserved(a) reserved
#define spu_lockline_lock() (++locked)
#define spu_lockline_unlock() (--locked)
#define spu_coh_notify_write_except(a,c) do {assert(locked); ++notified;} while(0)
TRANSFER

static void check_dma(void){
    spu_context c={old_ls,34};
    memset(c.ls,0x91,32);
    for(int i=0;i<2;i++){
        reserved=i;
        assert(!mfc_do_transfer(&c,0,0x10000,32,MFC_PUT_CMD));
        assert(!memcmp(vm_base+0x10000,c.ls,32));
        assert(notified==i && !locked && wake==i+1 && g_ppu_wake_count_dma==wake);
        memset(c.ls,0,32);
        assert(!mfc_do_transfer(&c,0,0x10000,32,MFC_GET_CMD));
        assert(c.ls[0]==0x91 && c.ls[31]==0x91);
    }
    assert(mfc_do_transfer(&c,0,0x10001,32,MFC_PUT_CMD)==99);
    assert(mfc_do_transfer(&c,0,0x10000,17,MFC_GET_CMD)==99);
    g_spu_ls_watch_n=1;
    assert(mfc_do_transfer(&c,0,0x10000,32,MFC_PUT_CMD)==99);
    g_spu_ls_watch_n=0;
    lean=0;
    assert(mfc_do_transfer(&c,0,0x10000,32,MFC_GET_CMD)==99);
}

int main(void) {
    check_dma();
    for(int i=0;i<8192;i++) vm_base[i]=i*19;
    for(int pass=0;pass<2;pass++) {
        int id=MUSIC_LAYOUT?37:(pass?39:34);
        unsigned count=MUSIC_LAYOUT?(pass?26:21):(id==34?20:15);
        for(int seed=0;seed<256;seed++) {
            for(unsigned i=0;i<count;i++) {
                unsigned n=(i*17+seed)%101;
                unsigned src=(i+1)*128;
                if(i==1) n=128;
                if(i==5) src=0;
                list[i]=((uint64_t)n<<32)|src;
            }
            end = (seed & 1) ? 0xf000 : 0x20000;
            memset(old_ls,0xa5,sizeof old_ls);
            memcpy(new_ls,old_ls,sizeof old_ls);
            tv_geometry_driver=0;
            assert(!stage(id,count,old_ls));
            tv_geometry_driver=1;
            assert(stage(id,count,new_ls));
            assert(!memcmp(old_ls,new_ls,sizeof old_ls));
        }
        if (MUSIC_LAYOUT) {
            job_desc_size=JH_SIZE+count*8-1;
            assert(!stage(id,count,new_ls));
            job_desc_size=256;
            assert(!stage(34,20,new_ls) && !stage(39,15,new_ls));
        } else {
            assert(!stage(id,count-1,new_ls));
            assert(!stage(37,count,new_ls));
        }
        assert(!stage(32,count,new_ls));
    }
    s_vk.tv_defer=s_vk.windowed=s_vk.swapchain=1;
    finish(1);
    assert(!presents && !waits);
    s_vk.present_inflight=1;
    finish(1);
    assert(s_vk.present_inflight==2 && !waits && presents==1);
    finish(0);
    assert(!s_vk.present_inflight && waits==1 && presents==1);
    for(int i=0;i<4;i++) {
        s_vk.present_inflight=1;
        s_vk.present_readback=i==0;
        s_vk.dump_once_inflight=i==1;
        s_vk.tv_defer=i!=2;
        finish(i!=3);
        assert(!s_vk.present_inflight && waits==i+2 && presents==i+2);
    }
    puts("512 staging comparisons and presentation fence transitions passed");
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    build = parser.parse_args().build
    jobs = (build / "quiztv_spurs_job.c").read_text()
    vk = (build / "quiztv_rsx_vulkan_backend.c").read_text()
    stage = jobs[jobs.index("    const uint32_t zero_end = p"):jobs.index("    /* ---- context + descriptor")]
    start = vk.index("    if (!s_vk.present_inflight) return;", vk.index("static void vk_present_complete_locked("))
    finish = vk[start:vk.index("    s_vk.presented++;", start)]
    dma = (build / "buzz_list_put/spu_dma.h").read_text()
    start = dma.index("static inline int mfc_do_transfer(")
    transfer = dma[start:dma.index("\n}", start) + 2]
    with TemporaryDirectory() as work:
        source = HARNESS.replace("STAGING", stage).replace("FINISH", finish).replace("TRANSFER", transfer)
        source = source.replace("MUSIC_LAYOUT", "1" if "image_id == 37" in stage else "0")
        (Path(work) / "check.c").write_text(source)
        subprocess.run(["clang-cl", "/nologo", "/std:c17", "/I"+str(Path(__file__).resolve().parent),
                        "check.c"], cwd=work, check=True)
        subprocess.run([str(Path(work) / "check.exe")], cwd=work, check=True)


if __name__ == "__main__":
    main()
