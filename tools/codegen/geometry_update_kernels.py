"""Native register and private-LS paths for the pinned update's geometry loops."""
import re


# Each group is one of the seven disc kernels enabled in desktop builds.
# The update changes instruction scheduling, register allocation and loop exits.
KERNEL_BLOCKS = {
    0: (0x9008, 0x9158),                  # packed unit vectors
    1: (0xB738, 0xB7EC, 0xB7F8),          # weighted skinning
    3: (0x7990,),                          # triangle expansion
    4: (0x4F88, 0x5048, 0x5140, 0x5158),  # compact vertex output
    5: (0xC968, 0xCA08),                  # half-float input
    8: (0x9670,),                          # float3 input
    9: (0x4684, 0x46D8, 0x477C, 0x4790),  # vertex output
}


def bind_update_kernels(source, prefix):
    """Cache SPU vectors in host locals and use the shared SIMD LS operations.

    Preserve every branch back to the dispatcher, including mid-loop entries.
    Hooks and interrupt delivery therefore see the same block boundaries.
    """
    mask = sum(1 << k for k in KERNEL_BLOCKS)
    support = f"""
#include "native_geometry_ls.h"
#define BUZZ_GEOMETRY_IMPLEMENTED_MASK {mask}
extern unsigned buzz_geometry_active;
extern int buzz_geometry_debug;
extern void buzz_geometry_run(spu_context*, void (*)(spu_context*), int (*)(spu_context*), unsigned);
"""
    source = source.replace('#include "spu_helpers.h"', '#include "spu_helpers.h"\n' + support, 1)
    for kernel, blocks in KERNEL_BLOCKS.items():
        for pc in blocks:
            name = prefix + f"{pc:04X}"
            pattern = rf"(?ms)^void {name}\(spu_context\* ctx\) \{{(.*?)^\}}"
            match = re.search(pattern, source)
            if not match:
                raise ValueError(f"Missing geometry block {pc:04X}")
            body = match[1]
            if set(re.findall(r"ctx->(\w+)", body)) - {"pc", "gpr"} or re.search(
                r"spu_(?:wrch|rdch|halt|stop|drain|rchcnt)|SPU_RET_REG", body
            ):
                raise ValueError(f"Unexpected side effect at {pc:04X}")
            registers = sorted({int(i) for i in re.findall(r"ctx->gpr\[(\d+)\]", body)})
            writes = sorted({int(i) for i in re.findall(r"ctx->gpr\[(\d+)\] =", body)})
            loads = "\n".join(f"    u128 r{i} = ctx->gpr[{i}];" for i in registers)
            stores = "\n".join(f"    ctx->gpr[{i}] = r{i};" for i in writes)
            optimized = re.sub(r"ctx->gpr\[(\d+)\]", r"r\1", body)
            optimized = optimized.replace("spu_ls_read128(ctx,", "buzz_geometry_ls_read(memory,")
            optimized = optimized.replace("spu_ls_write128(ctx,", "buzz_geometry_ls_write(memory,")
            # SPU_RET reads the link register and returns void. Run it only
            # after spilling modified locals in the signature-compatible helper.
            optimized = optimized.replace("return;", "goto done;").replace("SPU_RET(ctx);", "goto ret;")
            ret = ("ret:\n" + stores + "\n    SPU_RET(ctx);\n") if "goto ret;" in optimized else ""
            replacement = f"""static void {name}_original(spu_context* ctx) {{{body}}}
static void {name}_locals(spu_context* ctx) {{
    uint8_t* memory = ctx->ls;
{loads}
{optimized}
done:
{stores}
    return;
{ret}}}
static int {name}_native(spu_context* ctx) {{
    if (ctx->ls != ctx->ls_store || buzz_geometry_debug || g_spu_ls_probe > 0 ||
        g_spu_ls_watch_n > 0 || g_spu_smc_watch > 0) return 0;
    {name}_locals(ctx);
    return 1;
}}
void {name}(spu_context* ctx) {{
    if (!(buzz_geometry_active & {1 << kernel})) {{ {name}_original(ctx); return; }}
    buzz_geometry_run(ctx, {name}_original, {name}_native, {kernel});
}}"""
            source = source[:match.start()] + replacement + source[match.end():]
    return source
