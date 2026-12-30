"""Build native control flow from each Quiz TV job's direct SPU edges."""
import hashlib
import re

from stages import STAGES, compile_stage

# Original PC, fingerprint of loop body, live register mapping.
INDEX = ("640674d0078d6110",
         "tv_indices(ctx,&r11,&r8,&r12,&r9,&r13,r10,r17,r16,r15,r14,&r18,&r19,&r20,&r21)")
KERNELS = {
    35: {"0A98": ("a10a7e07ed111cc4", "tv_gather_pairs(ctx->ls,&r6,&r7,&r8,r9,r81,r82)"),
         "0068": ("5d273f914b26f0dc", "tv_fill_blocks(ctx->ls,&r3,r4,&r5,r6)"),
         "0E58": ("db7040535ef2b82c", "tv_inputs(ctx->ls,&r8,&r10,&r9,&r11,r13._u32[0])")},
    36: {"0888": ("5205e2d26957f844", "tv_emit_records(ctx,&r4,&r12,&r13,r15,r16,r17,r19,r20,r86)"),
         "0788": ("2e9ed15faa40aa6d", "tv_emit_records(ctx,&r4,&r12,&r13,r15,r16,r17,r19,r20,r86)"),
         "0A18": ("c0e43253acfb1e7f", "tv_inputs(ctx->ls,&r8,&r11,&r9,&r12,r15._u32[0])")},
    37: {"3DF0": ("5d273f914b26f0dc", "tv_fill_blocks(ctx->ls,&r3,r4,&r5,r6)"),
         "5008": ("2509d5b741866b1c", "tv_inputs(ctx->ls,&r9,&r11,&r10,&r12,r14._u32[0])")},
    32: {"05D8": ("db7040535ef2b82c", "tv_inputs(ctx->ls,&r8,&r10,&r9,&r11,r13._u32[0])"),
         "0310": ("44fe2646fab2018c", "tv_palette(ctx,r92._u32[0],r26,&r20,&r87,&r18,&r25)")},
    33: {"0AA8": ("96d34d26f7b93932", "tv_inputs(ctx->ls,&r9,&r13,&r10,&r11,r14._u32[0])")},
    40: {"0B68": ("19d9502d4aecde3a", "tv_inputs(ctx->ls,&r9,&r11,&r10,&r12,r14._u32[0])")},
    34: {"13D8": ("286cc0e1ee62d000", "tv_inputs(ctx->ls,&r9,&r15,&r11,&r13,r16._u32[0])"),
         "69E4": INDEX},
    39: {"1858": ("3459e000a9f03d38", "tv_inputs(ctx->ls,&r10,&r14,&r11,&r12,r15._u32[0])"),
         "6E64": INDEX,
         "D5B8": ("804a8c1f0b6ecd2e",
                  "tv_project(ctx->ls,&r36,&r37,&r38,&r31,r34,r35,r32,r33,"
                  "(const u128[]){r56,r55,r44,r43,r42,r41,r40,r39},"
                  "(u128*[]){&r28,&r29,&r26,&r49,&r48,&r47,&r46,&r45},"
                  "(u128*[]){&r30,&r54,&r53,&r52,&r51,&r50})")},
}


def specialize(original, result, job):
    for pc, (digest, call) in KERNELS[job].items():
        name = "loc_0000" + pc
        body = original.split(name + ":")[1].split("goto " + name + ";")[0]
        if hashlib.sha256(body.encode()).hexdigest()[:16] != digest:
            raise ValueError(f"Recheck loop {job}/{pc}")
        anchor = "fast_" + name + ":"
        if result.count(anchor) != 1:
            raise ValueError(f"Missing native region {job}/{pc}")
        result = result.replace(anchor, f"        if (tv_jobs_enabled) {call};\n{anchor}")
    if job in (34, 39):
        pc = "000064E0" if job == 34 else "00006960"
        entry = f"void tv_job_{job}_spu_func_{pc}(spu_context* ctx) {{"
        if result.count(entry) != 1:
            raise ValueError(f"Missing index decoder {job}/{pc}")
        result = result.replace(entry, entry + """
        extern int tv_host_indices(spu_context*);
        if (tv_jobs_enabled && tv_locals == 1 && BUZZ_NATIVE_FP_MODE == 1 &&
            ctx->host_depth && tv_host_indices(ctx)) { SPU_RET(ctx); }""")
    return result.replace('#include "locals.h"', '#include "locals.h"\n#include "jobs.h"')


def fuse(source, job, original=None, vectorize=None):
    # Calls still own a host stack frame. Only jumps share one native function.
    # Preserve the SDK entry points for external and indirect transfers.
    prefix = f"tv_job_{job}_spu_func_"
    pattern = re.compile(r"^void " + prefix + r"([0-9A-F]{8})\(spu_context\* ctx\) \{\n(.*?)^}",
                         re.M | re.S)
    raw = {m[1]: m[2] for m in pattern.finditer(original or "")}
    matches = list(pattern.finditer(source))
    blocks = {m[1]: m[2] for m in matches}
    if not matches or len(matches) != len(blocks):
        raise ValueError("Missing or repeated job functions")
    gaps = pattern.sub("", source[matches[0].start():matches[-1].end()])
    if re.sub(r"/\*.*?\*/", "", gaps, flags=re.S).strip():
        raise ValueError("Unexpected job function layout")
    edge = re.compile(r"g_spu_trampoline_fn = " + prefix + r"([0-9A-F]{8}); return;")
    group = {pc: {pc} for pc in blocks}
    for pc, block in blocks.items():
        for dest in edge.findall(block):
            joined = group[pc] | group[dest]
            for member in joined:
                group[member] = joined
    parts = [source[:matches[0].start()], '#pragma push_macro("return")\n#undef return']

    if original is not None and job in (34, 39):
        targets = [f"    [0x{x}/4] = {prefix}{x}," for x in sorted(blocks)]
        parts.extend([f"#define TV_IMAGE {job}",
                      "static void (*const tv_targets[])(spu_context*) = {",
                      *targets, "};", '#include "driver.h"'])
        for pc, code in blocks.items():
            blocks[pc] = code.replace("spu_indirect_branch(ctx);", "tv_call_indirect(ctx);").replace(
                "spu_drain_call(ctx,", "tv_finish_call(ctx,")

        # The register assignments, lookahead and call-site liveness are image-specific.
        fingerprints = {34: "fae4805ed14eed76", 39: "7a397184211da3e0"}
        if hashlib.sha256(original.encode()).hexdigest()[:16] != fingerprints[job]:
            raise ValueError(f"Recheck host geometry setup for {job}")
        parts.append(host_pair(job, raw, blocks, prefix, group))

    def branch(match):
        pc = match[1]
        return (f"if (spu_hop_direct_ok(ctx, {prefix}{pc})) {{ "
                f"g_spu_trampoline_fn = 0; ++ctx->steps; goto entry_{pc}; }} "
                + match[0])

    if original is not None:
        roots = {pc for pc in blocks if pc == min(group[pc])}
        missing = {"0000" + pc for pc in STAGES[job]} - roots
        if missing or raw.keys() != blocks.keys():
            raise ValueError(f"Recheck job {job} stage boundaries: {sorted(missing)}")

    for pc in sorted(blocks):
        members = sorted(group[pc])
        if pc != members[0]:
            continue
        name = "flow_" + pc
        cases = [f"case 0x{x}: goto entry_{x};" for x in members]
        switch = "\n".join(["switch (start) {", *cases, "default: abort(); }"])
        if raw and pc.startswith("0000") and pc[4:] in STAGES[job]:
            parts.append(compile_stage(job, members, raw, switch,
                                       lambda s: edge.sub(branch, s), vectorize))
        else:
            parts.append(f"static __attribute__((noinline)) void {name}(spu_context* ctx, unsigned start) {{")
            parts.append(switch)
            for x in members:
                parts.extend([f"entry_{x}: {{", edge.sub(branch, blocks[x]), "return; }"])
            parts.append("}")
        for x in members:
            parts.append(f"void {prefix}{x}(spu_context* ctx) {{ {name}(ctx, 0x{x}); }}")
    parts.extend(['#pragma pop_macro("return")', source[matches[-1].end():]])
    return "\n".join(parts)


def host_pair(job, raw, blocks, prefix, group):
    # The driver calls decode and clip in succession. Only the image 39
    # caller crosses a basic block boundary. Keep both original calls for
    # unsupported jobs, exceptional transfers and differential checks.
    offset = 0 if job == 34 else 0x480
    first, last, mode = ("E10", "E20", 81) if job == 34 else ("1180", "1190", 86)
    def site(link):
        line = f"ctx->gpr[0] = spu_link(0x{link});"
        [(pc, body)] = [(pc, body) for pc, body in blocks.items() if line in body]
        return pc, body.index(line)
    entry, pos = site(first)
    exit_pc, tail = site(last)
    if exit_pc not in group[entry]:
        raise ValueError("Geometry calls split across native functions")
    after = blocks[exit_pc].index("\n",tail)
    blocks[exit_pc] = blocks[exit_pc][:after] + "\ntv_pair_done:;" + blocks[exit_pc][after:]
    blocks[entry] = blocks[entry][:pos] + f"""
        if (tv_geometry_driver && tv_locals && BUZZ_NATIVE_FP_MODE == 1 &&
            !ctx->irq_frame && !ctx->irq_saved && tv_pair(ctx,spu_shlqbyi(ctx->gpr[{mode}],4))) {{
            ctx->gpr[0]=spu_link(0x{last});
            ctx->pc=0x{last};
            goto tv_pair_done;
        }}
""" + blocks[entry][pos:]
    end = f"{0x641C + offset:08X}"
    blocks[end] = """
        extern void tv_check_cull(spu_context*);
        if (tv_locals == 2) tv_check_cull(ctx);
""" + blocks[end]

    # Reuse the image-specific viewport setup as read-only arithmetic.
    # No SPU stack spill, guest register writes or scratch publication.
    setup = []
    for pc in sorted(raw):
        if 0x5624 <= int(pc,16)-offset < 0x5954:
            setup.extend([f"viewport_{pc}:;",raw[pc]])
    code = "\n".join(setup)
    code = re.sub(r"ctx->pc = 0x\w+; g_spu_trampoline_fn = "+prefix+r"(\w+); return;",
                  r"goto viewport_\1;",code)
    code = code.replace("ctx->gpr[","r[")
    if "ctx" in code.replace("spu_ls_read128(ctx,", "") or "return;" in code:
        raise ValueError("Unexpected viewport effects")
    return f"""
extern int tv_cull(spu_context*,const u128*);
static int tv_pair(spu_context* ctx,u128 mode) {{
    if (mode._u32[0]<1 || mode._u32[0]>3) return 0;
    u128 r[128];
    r[38]=r[3]=ctx->gpr[3];
    r[80]=mode;
    goto viewport_{0x5624+offset:08X};
{code}
viewport_{0x5954+offset:08X}:
    return tv_cull(ctx,r);
}}
"""
