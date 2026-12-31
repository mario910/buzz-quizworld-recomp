"""Compare closed Quiz TV loops with the lifted SPU code using local snapshots."""
import argparse
import re
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

from flow import KERNELS
from lower import REG, eligible, vectorize

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
HEADER = r"""
#define SPU_LS_DEBUG_HOOKS 0
#include "spu_helpers.h"
#define BUZZ_NATIVE_FP_MODE 1
#include "native_image40_fp.h"
#include "locals.h"
#include "jobs.h"
static spu_context native, reference;
"""

MAIN = r"""
int main(int argc, char **argv) {
    u128 a, b, control;
    for (unsigned i=0; i<16; ++i) {
        a._u8[i]=i+1;
        b._u8[i]=i+17;
    }
    for (unsigned pair=0; pair<65536; ++pair) {
        for (unsigned i=0; i<8; ++i) control._u16[i]=(uint16_t)(pair+i);
        u128 expected=spu_shufb(a,b,control), actual=tv_shuffle(a,b,control);
        if (memcmp(&expected,&actual,16)) return 4;
        u128 lo, hi;
        tv_skin_pair(a,b,control,&lo,&hi);
        u128 x=spu_shufb(a,a,control), y=spu_shufb(b,b,control);
        if (memcmp(&lo,&x,16) || memcmp(&hi,&y,16)) return 5;
    }
    _mm_setcsr(_mm_getcsr() | 0xe040);
    uint32_t seed=123;
    for (unsigned i=0;i<65536;i++) {
        uint32_t mask = i%3==0 ? 255u : i%3==1 ? 0x7fffffffu : 0xffffffffu;
        for (int j=0;j<4;j++) {
            a._u32[j]=(seed=seed*1664525u+1013904223u)&mask;
            b._u32[j]=(seed=seed*1664525u+1013904223u)&mask;
        }
        u128 lo,hi;
        tv_skin_weights(a,b,&lo,&hi);
        u128 x=spu_cuflt_ref(a,155),y=spu_cuflt_ref(b,155);
        if (memcmp(&lo,&x,16) || memcmp(&hi,&y,16)) return 6;
    }
    puts("Skin shuffle and weight checks passed");
    for (int i=1;i<argc;i+=2) {
        FILE *f=fopen(argv[i+1],"rb");
        if (!f || fread(reference.gpr,1,sizeof(reference.gpr),f)!=sizeof(reference.gpr)
                || fread(reference.ls_store,1,SPU_LS_SIZE,f)!=SPU_LS_SIZE) return 2;
        fclose(f);
        native=reference;
        native.ls=native.ls_store;
        reference.ls=reference.ls_store;
        switch (atoi(argv[i])) {
CASES
        default: return 3;
        }
        if (memcmp(native.gpr,reference.gpr,sizeof(native.gpr)) ||
            memcmp(native.ls,reference.ls,SPU_LS_SIZE)) {
            fprintf(stderr,"Mismatch in %s\n",argv[i+1]);
            return 4;
        }
    }
    printf("%d loop samples matched\n",(argc-1)/2);
}
"""


def generate(build, samples):
    parts, cases, args = [HEADER], [], []
    for job, kernels in KERNELS.items():
        source = (build / f"quiztv_edge_{job}.c").read_text()
        for label in re.findall(r"^loc_[0-9A-F]{8}(?=:)", source, re.M):
            pc = label[-4:]
            files = sorted(samples.glob(f"loop-{job}-{label[4:]}-*.bin"))
            back = "goto " + label + ";"
            if not files or source.count(back) != 1:
                continue
            start = source.index(label + ":")
            end = source.index(back) + len(back)
            body = source[start:end]
            if not body or not all(eligible(line) for line in body.splitlines()):
                continue
            n = len(cases)
            regs = sorted(set(REG.findall(body)), key=int)
            init = "\n".join(f"u128 r{x}=ctx->gpr[{x}];" for x in regs)
            flush = "\n".join(f"ctx->gpr[{x}]=r{x};" for x in regs)
            call = kernels[pc][1] + ";" if pc in kernels else ""
            fast = vectorize(REG.sub(r"r\1", body), job)
            parts.append(f"static void reference_{n}(spu_context *ctx) {{\n{body}\n}}")
            parts.append(f"static void optimized_{n}(spu_context *ctx) {{\n{init}\n{call}\n{fast}\n{flush}\n}}")
            cases.append(f"case {n}: reference_{n}(&reference); optimized_{n}(&native); break;")
            for path in files:
                args.extend([str(n), path])
            print(job, pc, len(files))
    if not cases:
        raise ValueError("No matching closed loops")
    parts.append(MAIN.replace("CASES", "\n".join(cases)))
    return "\n".join(parts), args


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("samples", type=Path)
    args = parser.parse_args()
    code, files = generate(args.build, args.samples.resolve())
    with TemporaryDirectory() as work:
        (Path(work) / "check.c").write_text(code)
        subprocess.run(["clang-cl", "/nologo", "/O2", "/arch:AVX2", "/std:c17",
                        "/D_CRT_SECURE_NO_WARNINGS", "/I" + str(ROOT / "port"),
                        "/I" + str(ROOT / "ps3recomp/runtime/spu"), "/I" + str(HERE),
                        "check.c"], cwd=work, check=True)
        subprocess.run([Path(work) / "check.exe", *files], cwd=work, check=True)
