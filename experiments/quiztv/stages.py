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
    return f"""
static __attribute__((noinline)) void {name}_reference(spu_context* ctx, unsigned start) {{
{switch}
{branch(code)}
}}
static __attribute__((noinline)) void {name}_native(spu_context* ctx, unsigned start) {{
{init}
{switch}
{local}
link:
    ctx->pc=ctx->gpr[0]._u32[0];
    if (!ctx->host_depth) g_spu_trampoline_fn=spu_indirect_branch;
commit:
{flush}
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
