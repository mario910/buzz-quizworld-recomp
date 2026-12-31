// Pinned instruction ranges, register bindings and per-image stage roots.
struct Kernel { int job; const char *pc, *digest, *call; };
static const Kernel kernels[] = {
    {32, "05D8", "db7040535ef2b82c", "tv_inputs(ctx->ls,&r8,&r10,&r9,&r11,r13._u32[0])"},
    {32, "0310", "44fe2646fab2018c", "tv_palette(ctx,r92._u32[0],r26,&r20,&r87,&r18,&r25)"},
    {33, "0AA8", "96d34d26f7b93932", "tv_inputs(ctx->ls,&r9,&r13,&r10,&r11,r14._u32[0])"},
    {34, "13D8", "286cc0e1ee62d000", "tv_inputs(ctx->ls,&r9,&r15,&r11,&r13,r16._u32[0])"},
    {34, "69E4", "640674d0078d6110", "tv_indices(ctx,&r11,&r8,&r12,&r9,&r13,r10,r17,r16,r15,r14,&r18,&r19,&r20,&r21)"},
    {35, "0A98", "a10a7e07ed111cc4", "tv_gather_pairs(ctx->ls,&r6,&r7,&r8,r9,r81,r82)"},
    {35, "0068", "5d273f914b26f0dc", "tv_fill_blocks(ctx->ls,&r3,r4,&r5,r6)"},
    {35, "0E58", "db7040535ef2b82c", "tv_inputs(ctx->ls,&r8,&r10,&r9,&r11,r13._u32[0])"},
    {36, "0888", "5205e2d26957f844", "tv_emit_records(ctx,&r4,&r12,&r13,r15,r16,r17,r19,r20,r86)"},
    {36, "0788", "2e9ed15faa40aa6d", "tv_emit_records(ctx,&r4,&r12,&r13,r15,r16,r17,r19,r20,r86)"},
    {36, "0A18", "c0e43253acfb1e7f", "tv_inputs(ctx->ls,&r8,&r11,&r9,&r12,r15._u32[0])"},
    {37, "3DF0", "5d273f914b26f0dc", "tv_fill_blocks(ctx->ls,&r3,r4,&r5,r6)"},
    {37, "5008", "2509d5b741866b1c", "tv_inputs(ctx->ls,&r9,&r11,&r10,&r12,r14._u32[0])"},
    {39, "1858", "3459e000a9f03d38", "tv_inputs(ctx->ls,&r10,&r14,&r11,&r12,r15._u32[0])"},
    {39, "6E64", "640674d0078d6110", "tv_indices(ctx,&r11,&r8,&r12,&r9,&r13,r10,r17,r16,r15,r14,&r18,&r19,&r20,&r21)"},
    {39, "D5B8", "804a8c1f0b6ecd2e", "tv_project(ctx->ls,&r36,&r37,&r38,&r31,r34,r35,r32,r33,(const u128[]){r56,r55,r44,r43,r42,r41,r40,r39},(u128*[]){&r28,&r29,&r26,&r49,&r48,&r47,&r46,&r45},(u128*[]){&r30,&r54,&r53,&r52,&r51,&r50})"},
    {40, "0B68", "19d9502d4aecde3a", "tv_inputs(ctx->ls,&r9,&r11,&r10,&r12,r14._u32[0])"},
};
static const QMap<int, QStringList> stages = {
    {32, {"00002540", "00002CB8"}},
    {33, {"00002B50", "000032C8"}},
    {34, {"00009B68", "0000A2A8", "0000B300"}},
    {35, {}},
    {36, {}},
    {37, {"00000E90", "00004248"}},
    {39, {"000023D0", "00009FE8", "0000A728", "0000B780"}},
    {40, {"00002AD8", "00003250"}},
};
struct Unit { const char *hash, *pcs; };
static const QMap<QString, Unit> units = {
    {"001", {"3425a9d21364b3aa4c0bd35617b22fad87586f3b1b417f50c6b8ba677a579de2", "36800 39AE8 39B70 39D20 3AF88 3B4C8 3B6B0 3BC48 3D310 3E4E0 3EF00 3F7C8 40BD8"}},
    {"002", {"0b48b0d6462972b91948e836fecf5225aee0c1b14efd468f76e3158f34e682ca", "67C38 68F08 6CBF8 6D578 6EB58 70690 70FB8 7164C"}},
    {"003", {"d8441a200b435d305a3f2e3ae2cae2a9f7f4287bea26549b49064ab70e8923e8", "752A8 76020 834F0 85CF0"}},
};
