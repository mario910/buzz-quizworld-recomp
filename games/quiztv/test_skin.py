"""Compare every changed straight-line span of the generated EDGE stages."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from test_loops import HEADER, HERE, ROOT


def regions(source):
    for pc, paired in re.findall(r"void stage_(\w+)_paired\(.*?\n(.*?)\ncommit:", source, re.S):
        base = source.split(f"void stage_{pc}_base(")[1].split("\n", 1)[1].split("\ncommit:")[0]
        old, new = base.splitlines(), paired.splitlines()
        assert len(old) == len(new)
        pending = 0
        for i, (a, b) in enumerate(zip(old, new)):
            if a == b:
                continue
            if not pending:
                start = i
            assert "tv_skin_" in b or not b
            pending += 1 if b else -1
            assert pending >= 0
            if pending == 0:
                yield pc, old[start:i+1], new[start:i+1]
        assert pending == 0


def main(build):
    cases, stages = [], set()
    jobs = (37, 42) if (build/"quiztv_compute_42.c").exists() else (34, 39)
    for job in jobs:
        source = (build/f"quiztv_compute_{job}.c").read_text()
        for pc, old, new in regions(source):
            stages.add((job, pc))
            code = ["case %d: {" % len(cases)]
            for name, lines in (("reference", old), ("native", new)):
                text = re.sub(r"\br(\d+)\b", r"ctx->gpr[\1]", "\n".join(lines))
                code.append(f"{{ spu_context *ctx=&{name};\n{text}\n}}")
            cases.append("\n".join(code)+"\nbreak; }")
    assert {job for job, pc in stages} == set(jobs) and len(stages) > 6 and cases
    test = HEADER + r"""
int main(void) {
    uint32_t seed=9817;
    _mm_setcsr(_mm_getcsr() | 0xe040);
    reference.ls=reference.ls_store;
    native.ls=native.ls_store;
    for (unsigned i=0;i<SPU_LS_SIZE;++i)
        reference.ls[i]=(seed=seed*1664525u+1013904223u)>>24;
    for (int k=0;k<COUNT;++k) for (int pass=0;pass<32;++pass) {
        for (int i=0;i<128;++i) for (int n=0;n<4;++n)
            reference.gpr[i]._u32[n]=(seed=seed*1664525u+1013904223u)&(pass%2 ? 255u : ~0u);
        memcpy(native.gpr,reference.gpr,sizeof native.gpr);
        memcpy(native.ls,reference.ls,SPU_LS_SIZE);
        switch (k) {
CASES
        }
        if (memcmp(native.gpr,reference.gpr,sizeof native.gpr) ||
            memcmp(native.ls,reference.ls,SPU_LS_SIZE)) {
            fprintf(stderr,"Skin span mismatch %d pass %d\n",k,pass);
            return 1;
        }
    }
    printf("%d skin span comparisons passed\n",COUNT*32);
}
"""
    with tempfile.TemporaryDirectory() as work:
        Path(work, "skin.c").write_text(test.replace("COUNT", str(len(cases))).replace("CASES", "\n".join(cases)))
        subprocess.run(["clang-cl", "/nologo", "/O2", "/arch:AVX2", "/std:c17",
                        "/I"+str(ROOT/"port"), "/I"+str(ROOT/"ps3recomp/runtime/spu"),
                        "/I"+str(HERE), "skin.c"], cwd=work, check=True)
        subprocess.run([Path(work, "skin.exe")], cwd=work, check=True)


if __name__ == "__main__":
    main(Path(sys.argv[1]))
