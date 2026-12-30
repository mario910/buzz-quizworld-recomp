"""Replay projection and compaction from local loop snapshots."""
import subprocess
import argparse
from pathlib import Path
from tempfile import TemporaryDirectory
import test_indices as replay

HARNESS = r"""
static spu_context base, native, reference;
int tv_locals=2;
extern int tv_cull(spu_context*,const u128*);
static unsigned word(unsigned at) {
    unsigned v;
    memcpy(&v,base.ls+at,4);
    return __builtin_bswap32(v);
}
int main(int argc,char** argv) {
    _mm_setcsr(_mm_getcsr() | 0xe040);
    base.ls=base.ls_store;
    base.image_id=JOB;
    for(int k=1;k<argc;k++) {
        FILE* f=fopen(argv[k],"rb");
        if (!f || fread(base.gpr,1,sizeof(base.gpr),f)!=sizeof(base.gpr)
                || fread(base.ls,1,SPU_LS_SIZE,f)!=SPU_LS_SIZE) return 2;
        fclose(f);
        const unsigned cfg=base.gpr[38]._u32[0];
        if(cfg>SPU_LS_SIZE-320) return 3;
        const unsigned src=word(cfg+80);
        // Check real and inverted winding, then disable backface rejection.
        for(unsigned mode=1;mode<=3;++mode) {
            native=base;
            native.ls=native.ls_store;
            native.gpr[80]._u32[0]=mode;
            reference=native;
            reference.ls=reference.ls_store;
            tv_locals=1;
            if(!tv_cull(&native,native.gpr)) return 4;
            run(&reference);
            unsigned count=reference.gpr[5]._u32[0];
            if(count>65535 || src>SPU_LS_SIZE-count*2 ||
               native.gpr[3]._u32[0]!=count ||
               memcmp(native.ls+src,reference.ls+src,count*2) ||
               memcmp(native.ls+cfg+80,reference.ls+cfg+80,16) ||
               memcmp(native.ls+cfg+304,reference.ls+cfg+304,16)) {
                fprintf(stderr,"Image %d mode %u mismatch in %s\n",JOB,mode,argv[k]);
                return 5;
            }
        }
        // Reject inconsistent lookahead without touching guest state.
        native=base;
        native.ls=native.ls_store;
        native.gpr[45]._u32[0]++;
        if(tv_cull(&native,native.gpr) || memcmp(native.ls,base.ls,SPU_LS_SIZE)) return 6;
    }
    printf("Image %d: %d culls matched, %d invalid spans rejected\n",JOB,3*(argc-1),argc-1);
    return argc>1?0:3;
}
"""

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("samples", type=Path)
    args = parser.parse_args()
    replay.RANGES = {34:(0x5954,0x6460),39:(0x5DD4,0x68E0)}
    replay.HARNESS = HARNESS
    cc = ["clang-cl", "/nologo", "/O2", "/arch:AVX2", "/D_CRT_SECURE_NO_WARNINGS",
          "/I" + str(replay.ROOT / "port"), "/I" + str(replay.ROOT / "ps3recomp/runtime/spu")]
    with TemporaryDirectory() as work:
        subprocess.run(cc + ["/c", "/std:c++20", replay.ROOT / "experiments/quiztv/indices.cpp"],
                       cwd=work, check=True)
        for job,(pc,_) in replay.RANGES.items():
            files = sorted(args.samples.resolve().glob(f"loop-{job}-{pc:08X}-*.bin"))
            (Path(work) / "check.c").write_text(replay.reference(args.build, job))
            subprocess.run(cc + ["/std:c17", "check.c", "indices.obj"], cwd=work, check=True)
            subprocess.run([Path(work) / "check.exe", *files], cwd=work, check=True)
