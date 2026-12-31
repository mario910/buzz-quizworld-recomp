"""Promote SPU registers in closed compute regions, following QW's image40 adapter."""
import re
import sys
from pathlib import Path

REG = re.compile(r"ctx->gpr\[(\d+)\]")
LABEL = re.compile(r"loc_[0-9A-F]{8}")
LINE = re.compile(
    r" *(?:ctx->gpr\[\d+\] = spu_\w+\([^;{}]*\);|"
    r"spu_ls_write128\([^;{}]*\);|/\* nop \*/;|"
    r"loc_[0-9A-F]{8}:|if \(ctx->gpr\[\d+\]\._u32\[0\] [!=]= 0\) goto loc_[0-9A-F]{8};)"
)


def eligible(line):
    if line.strip() == "/* branch hint (ignored) */;":
        return True
    if not LINE.fullmatch(line):
        return False
    # Channel I/O, calls, status and other context effects are barriers.
    return "ctx" not in re.sub(r"spu_ls_(read|write)128\(ctx,", "", REG.sub("", line))


MATH = re.compile(r" *(r\d+) = spu_(fm|fma|fnms|fs|fcgt)\((r\d+(?:, r\d+){1,2})\);")


def vectorize(local, job=None):
    """Use QW's eight-lane kernels when the second operation can move up."""
    # Only these two images improved consistently on loop replays.
    if job in (32, 34):
        local = local.replace("spu_shufb(", "tv_shuffle(")
    lines = local.replace("spu_gbh(", "tv_clip_bits(").splitlines()
    for i, line in enumerate(lines):
        a = MATH.fullmatch(line)
        if not a:
            continue
        touched = set()
        written = set()
        for j in range(i, min(i + 10, len(lines))):
            other = lines[j]
            if "goto " in other or other.endswith(":"):
                break
            b = MATH.fullmatch(other)
            if j > i and b and a[2] == b[2] and b[1] not in touched:
                args = b[3].split(", ")
                if not written.intersection(args):
                    pairs = ", ".join(f"v8_pair({x}, {y})"
                                      for x, y in zip(a[3].split(", "), args))
                    lines[i] = f"        tv_split(v8_{a[2]}({pairs}), &{a[1]}, &{b[1]});"
                    lines[j] = ""
                    break
            touched.update(re.findall(r"\br\d+\b", other))
            written.update(re.findall(r"\b(r\d+) = ", other))
            # Earlier pairs write through two address arguments.
            written.update(re.findall(r"&(r\d+)", other))
    return "\n".join(lines)


def lower(source, job):
    lines = source.splitlines()
    out = []
    count = loops = size = 0
    i = 0
    while i < len(lines):
        start = i
        while i < len(lines) and eligible(lines[i]):
            i += 1
        if start == i:
            out.append(lines[i])
            i += 1
            continue
        block = "\n".join(lines[start:i])
        labels = set(LABEL.findall(block))
        if i-start < 16 or any(block.count(l) != source.count(l) for l in labels):
            out.append(block)
            continue
        used = sorted(set(map(int, REG.findall(block))))
        written = sorted(set(map(int, re.findall(REG.pattern + " =", block))))
        if not written:
            out.append(block)
            continue
        # The reference and optimized copies have disjoint C labels.
        local = LABEL.sub(lambda m: "fast_" + m[0], REG.sub(r"r\1", block))
        init = "\n".join(f"        u128 r{n} = ctx->gpr[{n}];" for n in used)
        flush = "\n".join(f"        ctx->gpr[{n}] = r{n};" for n in written)
        out.append(f"""
    {{
        spu_context *shadow = NULL;
        const int run_fast = tv_locals && BUZZ_NATIVE_FP_MODE == 1;
        if (run_fast && tv_locals == 2) {{
            static _Atomic int checked;
            if (!atomic_exchange(&checked, 1)) shadow = tv_clone(ctx);
        }}
        if (run_fast) {{
{init}
{vectorize(local, job)}
{flush}
        }}
        if (!run_fast || shadow) {{
            spu_context *live = ctx;
            if (shadow) ctx = shadow;
{block}
            ctx = live;
            if (shadow) tv_check(live, shadow, {job}, {start+1});
        }}
    }}""")
        count += 1
        size += i-start
        loops += block.count("goto ")
    if not loops:
        raise ValueError(f"No closed loops identified in {job}")
    print(f"Quiz TV {job}: {count} regions, {loops} loops, {size}/{len(lines)} lines")
    return "\n".join(out).replace('#include "native_image40_fp.h"',
                                  '#include "native_image40_fp.h"\n#include "locals.h"') + "\n"


if __name__ == "__main__":
    src, dest, image = sys.argv[1:4]
    from flow import specialize, fuse
    original = Path(src).read_text()
    result = lower(original, int(image))
    if "--jobs" in sys.argv:
        result = fuse(specialize(original, result, int(image)), int(image), original,
                      lambda block: vectorize(block, int(image)))
    if not Path(dest).exists() or Path(dest).read_text() != result:
        Path(dest).write_text(result)
