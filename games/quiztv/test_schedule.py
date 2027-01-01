"""Exercise the generated Windows pool, including host to SDK transitions."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
HARNESS = r"""
static _Thread_local uint32_t lane;
void spurs_job_set_spu_num(uint32_t id) { lane = id; }
uint32_t spurs_job_get_spu_num(void) { return lane; }
int spurs_job_idle_step(void) { return 0; }
void spurs_job_release_thread_context(void) {}
static unsigned seen[2][64], phases[2], host;
static void record(uint32_t ea, int index, uint32_t stride, uint32_t chain, unsigned scheduled) {
    assert(lane && lane <= 4 && chain >= 1 && chain <= 2);
    unsigned c = chain-1;
    assert(index >= 0 && index < 64 && stride == 64);
    assert(ea == 0x10000 + phases[c]*4096 + index*64);
    assert(scheduled == (host && !(phases[c]&1)));
    assert(__atomic_fetch_add(&seen[c][index],1,__ATOMIC_RELAXED) == 0);
}
static void normal(uint32_t ea, int index, uint32_t stride, uint32_t chain) {
    record(ea,index,stride,chain,0);
}
spurs_pool_job_fn tv_pool_entry(void) { return normal; }
int tv_describe(TvTask *t, const TvTask *prev) {
    (void)prev;
    return !(t->ea & 4096);
}
void tv_dispatch(const TvTask *t, uint32_t chain) {
    record(t->ea,t->index,t->stride,chain,1);
}
static unsigned advance(void *context, SpursPoolRange *out) {
    unsigned c = (unsigned)(uintptr_t)context;
    for (unsigned j=0; j<64; ++j) {
        assert(seen[c][j] == 1);
        seen[c][j] = 0;
    }
    if (++phases[c] == 256) return 0;
    out[0] = (SpursPoolRange){0x10000+4096*phases[c],64,64,0};
    return 1;
}
static DWORD WINAPI submit(void *arg) {
    SpursPoolRange r = {0x10000,64,64,0};
    assert(spurs_job_pool_run_sequence(1,5,4,&r,1,(unsigned)(uintptr_t)arg+1,normal,advance,arg));
    return 0;
}
int main(void) {
    host = atoi(getenv("QUIZTV_HOST_SCHEDULE"));
    HANDLE a = CreateThread(NULL,0,submit,NULL,0,NULL);
    HANDLE b = CreateThread(NULL,0,submit,(void*)1,0,NULL);
    assert(a && b);
    assert(WaitForSingleObject(a,10000) == WAIT_OBJECT_0);
    assert(WaitForSingleObject(b,10000) == WAIT_OBJECT_0);
    CloseHandle(a); CloseHandle(b);
    assert(phases[0] == 256 && phases[1] == 256);
    spurs_job_pool_shutdown();
    puts("Concurrent sequence checks passed");
}
"""


def main(build):
    pool = (build / "quiztv_spurs_job_pool.c").read_text()
    pool = pool.replace('#include "../platform/thread_name.h"', '#define ps3_set_thread_name(...) ((void)0)')
    pool = pool.replace('#include "../platform/win32_compat.h"', '#include <windows.h>')
    pool = pool.replace('#include "ps3emu/ps3_ftrace.h"', '''
#include <assert.h>
#define PS3_FT_ON() 0
#define ps3_ft_now() 0
#define ps3_ft_span(...) ((void)0)''')
    with tempfile.TemporaryDirectory() as work:
        Path(work, "pool.c").write_text(pool + HARNESS)
        for flags in ([], ["/DTV_SCHEDULE_MUSIC=1"]):
            subprocess.run(["clang-cl", "/nologo", "/O2", "/UNDEBUG", "/std:c17",
                            *flags, HERE/"test_dispatch.c"], cwd=work, check=True)
            subprocess.run([str(Path(work)/"test_dispatch.exe")], cwd=work, check=True)
        for src in (HERE/"test_groups.c", HERE/"test_schedule.cpp", Path(work)/"pool.c"):
            opts = ["/std:c++17", "/EHsc"] if src.suffix == ".cpp" else ["/std:c17"]
            subprocess.run(["clang-cl", "/nologo", "/O2", "/UNDEBUG", *opts,
                            "/I"+str(HERE.parents[1]/"ps3recomp/runtime/spu"), src],
                           cwd=work, check=True)
            for value in (("0", "1") if src.stem == "pool" else ("1",)):
                env = dict(os.environ, QUIZTV_HOST_SCHEDULE=value, SPURS_POOL_HELPERS="0",
                           SPURS_POOL_CALLER_HELP="0", SPURS_POOL_SPIN_US="5")
                subprocess.run([Path(work, src.stem+".exe")], cwd=work, check=True,
                               timeout=25, env=env)


if __name__ == "__main__":
    main(Path(sys.argv[1]))
