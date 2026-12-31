"""Promote just the sampled call-free task block, leaving its transfer intact."""
import hashlib
from pathlib import Path
import re
import sys
from lower import REG, eligible, vectorize


def optimize(source):
    digest = hashlib.sha256(source.encode()).hexdigest()
    if digest != "e022a857c5907f9cd5fc75696a8fe7d826f61f6ffff98c5602635de92deabc7c":
        raise ValueError("Recheck task 7 block boundaries and floating-point operations")
    entry = "void spu_0007_at_006B3D00_spu_func_000204F8(spu_context* ctx) {"
    prefix, rest = source.split(entry)
    body, tail = rest.split("        { ctx->pc = 0x20394;", 1)
    if not all(eligible(line) for line in body.strip("\n").splitlines()):
        raise ValueError("Task block has effects outside registers and LS")
    used = sorted(set(map(int, REG.findall(body))))
    written = sorted(set(map(int, re.findall(REG.pattern + " =", body))))
    init = "\n".join(f"    u128 r{i}=ctx->gpr[{i}];" for i in used)
    flush = "\n".join(f"    ctx->gpr[{i}]=r{i};" for i in written)
    local = vectorize(REG.sub(r"r\1", body))
    # The leaf has no calls, HALT or control transfers. Restore the caller's
    # FP state before returning to the normal task dispatcher.
    return prefix + f"""
static void tv_task_reference(spu_context* ctx) {{
{body}
}}
#define BUZZ_NATIVE_FP_MODE 1
#include "native_image40_fp.h"
#include "locals.h"
static void tv_task_native(spu_context* ctx) {{
    unsigned saved = _mm_getcsr();
    _mm_setcsr(saved | 0xe040);
{init}
{local}
{flush}
    _mm_setcsr(saved);
}}
#undef spu_fa
#undef spu_fs
#undef spu_fm
#undef spu_fma
#undef spu_fms
#undef spu_fnms
extern int tv_jobs_enabled;
{entry}
    if (!tv_locals || !tv_jobs_enabled) tv_task_reference(ctx);
    else {{
        static _Thread_local unsigned seen;
        spu_context* shadow = NULL;
        if (tv_locals == 2 && seen < 32) shadow = tv_clone(ctx);
        tv_task_native(ctx);
        if (!seen) fprintf(stderr,"[tv-task] native 204F8 enabled\\n");
        if (seen < 32) ++seen;
        if (shadow) {{
            tv_task_reference(shadow);
            tv_check(ctx,shadow,7,0x204F8);
        }}
    }}
""" + "        { ctx->pc = 0x20394;" + tail


if __name__ == "__main__":
    path = Path(sys.argv[2])
    out = optimize(Path(sys.argv[1]).read_text())
    if not path.exists() or path.read_text() != out:
        path.write_text(out)
