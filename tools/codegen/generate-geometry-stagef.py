"""Route image 41's hot SPU kernels through port/native_stagef.cpp.

Leaf kernels (entered by brsl or a tail jump, leaving through `bi $0`):
  0x6338  stage-F vertex loop (0x6338/0x63E8), entered from 0x60E8/0x653C/0x654C
  0xC3A0  float4 array x 4x4 matrix (loop 0xC488), called from 0x33C/0x400/0x454
  0x2C10  normalize an array of vectors (loop 0x2D00), called from 0x470/0x12E0
For each, the generated translation unit keeps the lifted body as
`..._reference` and puts a wrapper under the original name that hands the
call to buzz_stagef_run(ctx, reference, native, kernel). The native code
(port/native_stagef_loop.h) is included into this translation unit so it is
compiled with the lift's own float helpers and flags.

The cull loop (0x6D28 -> 0x6E00/0x6DF8 -> 0x6888) is a mid-function region:
its entry wrapper routes to buzz_stagef_cull_run. Analysis probes sit on the
cull loop's ends and on the normal decoder case (0x8FD4 -> 0x82B8).

Reproducible derived output: never edit port/spu. Modes are chosen at run
time (BUZZ_STAGEF, BUZZ_STAGEF_KERNELS; see native_stagef.cpp).
"""

from pathlib import Path as _Path
import sys as _sys
_sys.path.insert(0, str(_Path(__file__).resolve().parents[2]))
from pathlib import Path
import re
import hashlib
import argparse

parser = argparse.ArgumentParser()
parser.add_argument("--arm64", action="store_true")
parser.add_argument("--update-host", action="store_true", help="Bind the reviewed 1.02 geometry data path")
args = parser.parse_args()
arm64 = args.arm64
if args.update_host and not arm64:
    parser.error("--update-host requires --arm64")

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "port/spu/buzz_job_6eba"
DEST = ROOT / "analysis" / ("stagef-geometry-arm64" if arm64 else "stagef-geometry")
PREFIX = "buzz_job_6eba_spu_func_0000"
# (entry pc, native function, kernel id) -- the id is a bit in BUZZ_STAGEF_KERNELS
KERNELS = (("6338", "buzz_stagef_native_loop", 0),
           ("C3A0", "buzz_stagef_native_xform", 1),
           ("2C10", "buzz_stagef_native_normalize", 2))

source = (SOURCE / "spu_recomp.c").read_text()
digest = hashlib.sha256((SOURCE / "spu_recomp.c").read_bytes()).hexdigest()
# EU 1.00 twice: the second lift adds EU100_EXTRA_STARTS (build-disc100-
# reference.py); the kernel and probe bodies below are byte-identical.
DISC100 = {"5ae9232d4f2d47004b687251b479b4515c1f2ea46e9f868332e3305a4a13434e",
           "5368d1c2e3cdea0e6e3eb594e69cc7404b46980977aadbcbc3b5b9db6edff812"}
if digest not in DISC100 | {"7727abc0b151a75b9d480102192f2aac6b623da117d23e20662b8b7e02b3bd82"}:
    raise SystemExit("Unreviewed geometry image; do not infer the native ABI from addresses")
disc100 = digest in DISC100


def localize_arm64_block(text, pc, edge=None):
    """Keep SPU registers in host locals within a block, including local back edges."""
    name = PREFIX + pc
    match = re.search(rf"(?ms)^void {name}\(spu_context\* ctx\) \{{(.*?)^\}}", text)
    if not match:
        raise SystemExit(f"Missing ARM64 Stage F block {pc}")
    body = match[1]
    reference_body = body
    prologue = ""
    if edge:
        # The two instructions on the back edge only move registers. Keep their result
        # local on the back edge instead of spilling/reloading the entire bank.
        back_pc, counter, dst1, src1, dst2, src2 = edge
        back = re.search(rf"(?ms)^void {PREFIX}{back_pc}\(spu_context\* ctx\) \{{(.*?)^\}}", text)
        expected = [f"ctx->gpr[{dst1}] = spu_ori(ctx->gpr[{src1}], 0);",
                    f"ctx->gpr[{dst2}] = spu_shlqbyi(ctx->gpr[{src2}], 0);",
                    f"{{ ctx->pc = 0x{pc}; g_spu_trampoline_fn = {name}; return; }}"]
        if not back or [s.strip() for s in back[1].splitlines() if s.strip()] != expected:
            raise SystemExit(f"Geometry back edge {back_pc} changed; re-audit before fusing")
        branch = (f"if (ctx->gpr[{counter}]._u32[0] != 0) {{ ctx->pc = 0x{back_pc}; "
                  f"g_spu_trampoline_fn = {PREFIX}{back_pc}; return; }}")
        if body.count(branch) != 1:
            raise SystemExit("Expected one geometry-loop back edge")
        # Stop at a finite quantum and use ordinary dispatch when hooks, a
        # return boundary or interrupts make internal boundaries observable.
        prologue = ("    unsigned fused_pairs = 0;\n"
                    f"    const unsigned fusion_budget = buzz_spu_pure_loop_budget(ctx, 0x{back_pc}, 0x{pc});\n")
        body = f"\nloc_0000{pc}:\n" + body
        body = body.replace(branch,
            f"if (ctx->gpr[{counter}]._u32[0] != 0 && fused_pairs + 1 < fusion_budget) {{\n"
            f"            ctx->gpr[{dst1}] = ctx->gpr[{src1}]; ctx->gpr[{dst2}] = ctx->gpr[{src2}];\n"
            f"            ++fused_pairs; goto loc_0000{pc};\n        }}\n        " + branch)
    if set(re.findall(r"ctx->(\w+)", body)) - {"gpr", "pc"} or re.search(
            r"\b(?:spu_(?:wrch|rdch|stop|mfc|halt|drain|indirect)\w*|SPU_(?!RET\b)\w+)\(", body):
        raise SystemExit(f"Unexpected side effect in ARM64 Stage F block {pc}")
    registers = sorted(set(map(int, re.findall(r"ctx->gpr\[(\d+)\]", body))))
    written = sorted(set(map(int, re.findall(r"ctx->gpr\[(\d+)\] =", body))))
    if 0 in written:
        raise SystemExit(f"ARM64 Stage F block {pc} writes the return address")
    declarations = "\n".join(f"    u128 r{reg} = ctx->gpr[{reg}];" for reg in registers)
    flush = " ".join(f"ctx->gpr[{reg}] = r{reg};" for reg in written)
    local = re.sub(r"ctx->gpr\[(\d+)\]", r"r\1", body)
    local = local.replace("spu_ls_read128(ctx,", "buzz_geometry_ls_read(ls,")
    local = local.replace("spu_ls_write128(ctx,", "buzz_geometry_ls_write(ls,")
    local = re.sub(r"\b(return;|SPU_RET\(ctx\);)", lambda exit: f"{flush} {exit[0]}", local)
    if edge:
        # Flush accounting only on a real dispatch exit, after register state
        # has been published for observers at the next ordinary boundary.
        local = local.replace("return;", f"buzz_spu_pure_loop_hops(ctx, 0x{back_pc}, 0x{pc}, fused_pairs); return;")
    wrapper = (
        f"static void {name}_reference(spu_context* ctx) {{{reference_body}}}\n"
        f"void {name}(spu_context* ctx) {{\n"
        f"    if (buzz_stagef_mode != 1 || !buzz_stagef_arm_admit(ctx)) {{ {name}_reference(ctx); return; }}\n"
        f"    uint8_t* ls = ctx->ls;\n{prologue}{declarations}\n{local}}}"
    )
    return text[:match.start()] + wrapper + text[match.end():]


if disc100:
    # The vertex algorithm is shared; its input register allocation is mapped
    # explicitly in the native header. Cull stays reference until reviewed.
    KERNELS = (("63E0", "buzz_stagef_native_loop", 0),
               ("C518", "buzz_stagef_native_xform", 1),
               ("2C00", "buzz_stagef_native_normalize", 2))
if arm64:
    KERNELS = tuple(kernel for kernel in KERNELS if kernel[2] in (1, 2))
header = "native_stagef_neon.h" if arm64 else "native_stagef_loop.h"
included = False
for pc, native, kernel in sorted(KERNELS, key=lambda k: int(k[0], 16)):
    name = PREFIX + pc
    match = re.search(rf"(?m)^void {name}\(spu_context\* ctx\) \{{", source)
    if not match:
        raise SystemExit(f"missing {name}")
    body_end = source.index("\n}", match.end())
    body = source[match.end():body_end]
    # Only LS and registers: any channel or DMA access would widen the contract.
    if re.search(r"spu_(?:wrch|rdch|stop|mfc)", body):
        raise SystemExit(f"0x{pc} has side effects beyond LS and registers")
    wrapper = ""
    if not included:   # the first kernel in address order precedes every user
        if disc100:
            wrapper += "\n#define BUZZ_STAGEF_DISC100 1\n"
        wrapper += f'\n#include "{header}"\n'
        wrapper += ("extern void buzz_stagef_run(spu_context* ctx, void (*reference)(spu_context*),\n"
                    "                            int (*native)(spu_context*), int kernel);\n"
                    "extern int buzz_stagef_mode;\n")
        included = True
    wrapper += f"""void {name}(spu_context* ctx) {{
    if (!buzz_stagef_mode) {{ {name}_reference(ctx); return; }}
    buzz_stagef_run(ctx, {name}_reference, {native}, {kernel});
}}
"""
    source = (source[:match.start()] + f"void {name}_reference(spu_context* ctx) {{"
              + body + "\n}\n" + wrapper + source[body_end + 2:])

if arm64 and not disc100:
    source = source.replace('#include "spu_helpers.h"',
                            '#include "spu_helpers.h"\n#include "spu_neon_rtz.h"', 1)
if arm64:
    source = source.replace('#include "native_stagef_neon.h"',
                            '#include "native_stagef_neon.h"\n#include "spu_pure_loop.h"', 1)
    # Fall back to the original boundaries when interrupts or hooks are armed.
    if disc100:
        source = localize_arm64_block(source, "6490")
        source = localize_arm64_block(source, "6EE8", ("6EE0", 101, 54, 39, 32, 35))
    else:
        # 1.02 uses a different register allocation and two culling loops.
        source = localize_arm64_block(source, "63E8")
        source = localize_arm64_block(source, "6E00", ("6DF8", 92, 49, 40, 32, 36))
        source = localize_arm64_block(source, "6A48", ("6A40", 37, 91, 64, 40, 65))

for pc in (() if arm64 else ("6E08",) if disc100 else ("6D28", "6888", "8FD4", "82B8")):
    probe = PREFIX + pc
    m = re.search(rf"(?m)^void {probe}\(spu_context\* ctx\) \{{", source)
    if not m:
        raise SystemExit(f"missing {probe}")
    route = ""
    if pc in ("6D28", "6E08"):
        exit_pc, base_reg, kept_reg = ("6958", 37, 50) if disc100 else ("6888", 39, 51)
        route = (f"    if (buzz_stagef_mode) {{ buzz_stagef_cull_run(ctx, {probe}_body,"
                 f" buzz_stagef_native_cull, {PREFIX}{exit_pc}, {base_reg}, {kept_reg}); return; }}\n")
    source = (source[:m.start()] + "extern void buzz_stagef_probe(spu_context*, unsigned);\n"
              "extern void buzz_stagef_cull_run(spu_context*, void (*)(spu_context*),\n"
              "    int (*)(spu_context*), void (*)(spu_context*), unsigned, unsigned);\n"
              "extern int buzz_stagef_probe_on;\n"
              f"static void {probe}_body(spu_context* ctx);\n"
              f"void {probe}(spu_context* ctx) {{\n"
              + ("" if disc100 else f"    if (buzz_stagef_probe_on) buzz_stagef_probe(ctx, 0x{pc});\n")
              + route +
              f"    {probe}_body(ctx);\n}}\n"
              f"static void {probe}_body(spu_context* ctx) {{" + source[m.end():])
if args.update_host:
    if disc100:
        raise SystemExit("The update host adapter requires the pinned 1.02 lift")
    from geometry_update_kernels import bind_update_kernels
    from geometry_update_ring import bind_update_ring
    # Specialize the common update ABI. Other job families retain the lift.
    source = source.replace('#include "spu_recomp.h"',
                            '#include "spu_recomp.h"\n#define BUZZ_GEOMETRY_UPDATE_HOST_ABI 1\n'
                            '#include "native_geometry_update.h"')
    source = "#define BUZZ_GEOMETRY_HOST_NEON 1\n#define BUZZ_GEOMETRY_LS_DRIVER 1\n" + source
    source = bind_update_kernels(source, PREFIX)
    source = bind_update_ring(source, PREFIX)
    entries = ("AB18", "0C18", "02B0", "AD50", "6558", "2B90", "3770",
               "2DC0", "5460", "3598", "1308", "0660", "32C8", "27B0")
    table = "    static const buzz_geometry_job_functions update_functions = {" + ", ".join(
        PREFIX + pc for pc in entries) + "};"
    root = PREFIX + "1C30"
    signature = f"void {root}(spu_context* ctx) {{"
    if source.count(signature) != 1:
        raise SystemExit("Missing 1.02 geometry driver")
    source = source.replace(signature, f"static void {root}_body(spu_context* ctx);\n" + signature +
                            f"\n{table}\n    buzz_geometry_update_run(ctx, {root}_body, &update_functions);\n}}\n"
                            f"static void {root}_body(spu_context* ctx) {{")
    # Original driver paths can still call these command encoders.
    command_table = ", ".join(PREFIX + pc for pc in ("32C8", "04B0", "0030", "27B0"))
    for pc, encoder in (("1308", "full"), ("0660", "position")):
        fn = PREFIX + pc
        signature = f"void {fn}(spu_context* ctx) {{"
        if source.count(signature) != 1:
            raise SystemExit(f"Missing 1.02 command encoder at {pc}")
        source = source.replace(signature, f"static void {fn}_body(spu_context* ctx);\n" + signature +
            f"\n    static const buzz_geometry_command_functions commands = {{{command_table}}};" +
            f"\n    buzz_geometry_job_emit_{encoder}(ctx, {fn}_body, &commands);\n}}\n" +
            f"static void {fn}_body(spu_context* ctx) {{")
    for link, callee, native in (
            ("2104", "AB18", ""), ("2178", "02B0", ""), ("2188", "AD50", ""),
            ("2194", "6558", "buzz_geometry_update_indices(ctx);"),
            ("2258", "5460", "buzz_geometry_update_vertices(ctx);")):
        call = rf"(?m)^        ctx->gpr\[0\] = spu_link\(0x{link}\); [^\n]*{PREFIX}{callee}\(ctx\);[^\n]*$"
        def replace_call(match):
            fallback = "        if (!buzz_geometry_update_active(ctx)) { " + match[0].strip() + " }"
            return fallback + (" else { " + native + " }" if native else "")
        source, count = re.subn(call, replace_call, source)
        if count != 1:
            raise SystemExit(f"Unexpected 1.02 geometry call at {link}")
DEST.mkdir(parents=True, exist_ok=True)
(DEST / "spu_recomp.c").write_text(source)
(DEST / "spu_recomp.h").write_text((SOURCE / "spu_recomp.h").read_text())
print(f"Generated stage F wrappers ({', '.join(k[0] for k in KERNELS)}) in {DEST}")
