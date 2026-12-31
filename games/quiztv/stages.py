"""Compile call-free EDGE subprograms with one register lifetime per invocation."""
import re

# Entry PCs for each family, before branch grouping. Several dispatch targets
# (e.g. skin influence counts) share a common exit and hence one group.
STAGES = {
    35: set(),
    36: set(),
    37: {"0E90", "4248"},
    34: {"9B68", "A2A8", "B300"},
    39: {"23D0", "9FE8", "A728", "B780"},
    32: {"2540", "2CB8"},
    33: {"2B50", "32C8"},
    40: {"2AD8", "3250"},
}

REG = re.compile(r"ctx->gpr\[(\d+)\]")
PAIR = re.compile(r" +(r\d+) = (?:(?:tv_shuffle|spu_shufb)\((r\d+), \2, (r\d+)\)|spu_cuflt\((r\d+), 155\));")


def skin_pairs(code):
    """Pair independent permutations or weight conversions in one basic block."""
    lines = code.splitlines()
    for i, line in enumerate(lines):
        a = PAIR.fullmatch(line)
        if not a:
            continue
        touched, written = set(), set()
        for j in range(i, min(i+12, len(lines))):
            text = lines[j]
            if text and not re.fullmatch(r" +(?:r\d+ = (?:spu_\w+|tv_shuffle)|tv_split|spu_ls_write128|tv_skin_\w+)\([^;{}]*\);", text):
                break
            b = PAIR.fullmatch(text)
            if j > i and b and a[3] == b[3] and b[1] not in touched and not written.intersection(b.groups()[1:]):
                args = f"{a[2]}, {b[2]}, {a[3]}" if a[3] else f"{a[4]}, {b[4]}"
                op = "pair" if a[3] else "weights"
                lines[i] = f"        tv_skin_{op}({args}, &{a[1]}, &{b[1]});"
                lines[j] = ""
                break
            touched.update(re.findall(r"\br\d+\b", text))
            written.update(re.findall(r"\b(r\d+) = ", text))
            written.update(re.findall(r"&(r\d+)", text))
    return "\n".join(lines)


def compile_stage(job, members, raw, switch, branch, vectorize):
    pc = members[0]
    name = "stage_" + pc
    code = "\n".join(f"entry_{x}: {{\n{raw[x]}\nreturn; }}" for x in members)
    fields = set(re.findall(r"ctx->(\w+)", code))
    calls = set(re.findall(r"\b(\w+)\(ctx[,)]", code))
    if fields - {"pc", "gpr"} or calls - {"SPU_RET", "spu_ls_read128", "spu_ls_write128"}:
        raise ValueError(f"Side effects in stage {job}/{pc}")
    used = sorted(set(map(int, REG.findall(code))))
    written = sorted(set(map(int, re.findall(REG.pattern + " =", code))))
    if 0 in written:
        raise ValueError("Unexpected change to link register")
    init = "\n".join(f"u128 r{n}=ctx->gpr[{n}];" for n in used)
    flush = "\n".join(f"ctx->gpr[{n}]=r{n};" for n in written)
    local = REG.sub(r"r\1",code)
    # Never move a calculation across a label, branch, return or host call.
    straight = re.compile(r"(?m)(?:^ +(?:r\d+ = spu_\w+\([^;]*\);|spu_ls_write128\([^;]*\);|/\* .*? \*/;)\n)+")
    local = straight.sub(lambda m: vectorize(m[0]) + "\n", local)
    local = branch(local).replace("return;", "goto commit;")
    local = local.replace("SPU_RET(ctx);", "goto link;")
    variants = [("base", local)]
    dispatch = f"{name}_base(ctx,start);"
    if job in (34, 39) and pc != "000023D0":
        fast = skin_pairs(local)
        if "tv_skin_" not in fast:
            raise ValueError(f"No skin pairs for {job}/{pc}")
        variants.append(("paired", fast))
        dispatch = f"""if (tv_skin_simd) {{
        static _Thread_local int seen;
        if (!seen) {{
            seen = 1;
            if (getenv("QUIZTV_FRAME_PROFILE")) fprintf(stderr,"[tv-skin] {job}/{pc}\\n");
        }}
        {name}_paired(ctx,start);
    }} else """ + dispatch
    implementations = "".join(f"""
static __attribute__((noinline)) void {name}_{suffix}(spu_context* ctx, unsigned start) {{
{init}
{switch}
{body}
link:
    ctx->pc=ctx->gpr[0]._u32[0];
    if (!ctx->host_depth) g_spu_trampoline_fn=spu_indirect_branch;
commit:
{flush}
}}
""" for suffix, body in variants)
    return f"""
static __attribute__((noinline)) void {name}_reference(spu_context* ctx, unsigned start) {{
{switch}
{branch(code)}
}}
{implementations}
static inline void {name}_native(spu_context* ctx, unsigned start) {{
    {dispatch}
}}
static void flow_{pc}(spu_context* ctx, unsigned start) {{
    if (!tv_jobs_enabled || !tv_locals || BUZZ_NATIVE_FP_MODE != 1) {{
        {name}_reference(ctx,start);
        return;
    }}
    if (tv_locals == 2) {{
        static _Atomic unsigned checks;
        if (atomic_fetch_add(&checks,1) < 64) {{
            spu_context *copy=tv_clone(ctx);
            void (*saved)(spu_context*)=g_spu_trampoline_fn;
            {name}_reference(copy,start);
            void (*expected)(spu_context*)=g_spu_trampoline_fn;
            g_spu_trampoline_fn=saved;
            {name}_native(ctx,start);
            if (ctx->pc!=copy->pc || ctx->steps!=copy->steps || expected!=g_spu_trampoline_fn ||
                memcmp(ctx->gpr,copy->gpr,sizeof(ctx->gpr)) || memcmp(ctx->ls,copy->ls,SPU_LS_SIZE)) {{
                fprintf(stderr,"[quiztv-stage] MISMATCH {job}/{pc} entry=%x\\n",start);
                abort();
            }}
            free(copy);
            fprintf(stderr,"[quiztv-stage] verified {job}/{pc} entry=%x\\n",start);
            return;
        }}
    }}
    {name}_native(ctx,start);
}}
"""
