"""Replay trusted, local BCES00305 LS samples in a clang-cl developer shell."""
import argparse
import re
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[2]
RANGES = {34: (0x64E0, 0x6DE0), 39: (0x6960, 0x7260)}

HARNESS = r"""
int tv_locals=0;
static spu_context base, native, reference;
extern int tv_decode_indices(spu_context*);
static unsigned word(unsigned at) {
    unsigned v;
    memcpy(&v, base.ls+at, 4);
    return __builtin_bswap32(v);
}
int main(int argc, char **argv) {
    base.ls=base.ls_store;
    base.image_id=JOB;
    unsigned tested=0;
    for (int k=1; k<argc; ++k) {
        FILE* f=fopen(argv[k],"rb");
        if (!f || fread(base.ls,1,SPU_LS_SIZE,f)!=SPU_LS_SIZE) return 2;
        fclose(f);
        const unsigned n=word(0x3fbd8)>>16;
        const unsigned src=word(0x3fbc0);
        if (n!=(JOB==34?20:15) || src>=SPU_LS_SIZE) return 3;
        uint64_t conf=src;
        for (unsigned i=0;i<n-4;++i) conf+=(word(0x3fc30+i*8)+15ull)&~15ull;
        if (conf+16>SPU_LS_SIZE) return 4;
        const unsigned stack=0x38000, config=stack+240;
        base.gpr[1]._u32[0]=stack;
        base.gpr[3]._u32[0]=config;
        base.gpr[4]._u32[0]=src;
        memcpy(base.ls+config,base.ls+conf,16);
        reference=base;
        reference.ls=reference.ls_store;
        native=base;
        native.ls=native.ls_store;
        if (!tv_decode_indices(&native)) continue;
        run(&reference);
        unsigned size=(word(config+8)&65535)*2;
        if (src+size>SPU_LS_SIZE || memcmp(reference.ls+src,native.ls+src,size) ||
            memcmp(reference.ls+config+80,native.ls+config+80,16)) {
            fprintf(stderr,"Decoder mismatch in %s\n",argv[k]);
            return 5;
        }
        ++tested;
    }
    printf("Image %d: %u matched, %u fell back\n",JOB,tested,argc-1-tested);
    return tested ? 0 : 6;
}
"""


def reference(build, job):
    start, end = RANGES[job]
    source = (build / f"quiztv_edge_{job}.c").read_text()
    prefix = f"tv_job_{job}_spu_func_"
    blocks = re.findall(r"^void " + prefix + r"(\w+)\(spu_context\* ctx\) \{\n(.*?)^}",
                        source, re.M | re.S)
    code = ['#define SPU_LS_DEBUG_HOOKS 0', '#include "spu_helpers.h"',
            '#undef SPU_RET', '#define SPU_RET(ctx) return',
            f'#define JOB {job}', 'static void run(spu_context* ctx) {', f'goto L{start:08X};']
    for pc, body in blocks:
        if start <= int(pc, 16) < end:
            code.append(f"L{pc}:")
            code.append(re.sub(r"g_spu_trampoline_fn = " + prefix + r"(\w+); return;",
                               r"goto L\1;", body))
    code.extend([f"L{end:08X}: return;", "}", HARNESS])
    return "\n".join(code)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("samples", type=Path)
    args = parser.parse_args()
    cc = ["clang-cl", "/nologo", "/O2", "/arch:AVX2", "/D_CRT_SECURE_NO_WARNINGS",
          "/I" + str(ROOT / "port"), "/I" + str(ROOT / "ps3recomp/runtime/spu")]
    with TemporaryDirectory() as work:
        subprocess.run(cc + ["/c", "/std:c++20", ROOT / "experiments/quiztv/indices.cpp"],
                       cwd=work, check=True)
        for job in RANGES:
            files = sorted(args.samples.resolve().glob(f"sample-{job}-*.bin"))
            (Path(work) / "check.c").write_text(reference(args.build, job))
            subprocess.run(cc + ["/std:c17", "check.c", "indices.obj"], cwd=work, check=True)
            subprocess.run([Path(work) / "check.exe", *files], cwd=work, check=True)
