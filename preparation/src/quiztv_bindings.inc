// Pinned instruction ranges, register bindings and per-image stage roots.
struct Kernel { int job; const char *pc, *digest, *call; };
// Both Brain discs share these lifts. Pin the entire image before selecting
// stage roots or reusing a loop with identical register bindings from Quiz TV.
struct BrainImage { QString hash; QStringList stages; QMap<QString, QString> loops; };
static const QMap<int, BrainImage> brainImages = {
    {32, {"e2ff558f54d71641e69cd664c4cb67c00b6cb7ac05b6bc4614df24e22aac9afe", {"000024C0","00002C38"}, {{"05D8","05C8"}}}},
    {33, {"9793a6fc498003d9d59a1a097046d765fc05a74e34140057d53445ff3ad8cd79", {"00002AD0","00003248"}, {{"0AA8","0A98"}}}},
    {34, {"9e883e647dd50d5770b927c0523708120c03764083ff7c6c48f56f08d0d89c9c", {"000095C8","00009D08","0000BE78"}, {{"13D8","1360"}}}},
    {35, {"ecd1ab607b44eaa9e0d6dc32d0f161cb8bc77191350cb2114b4666827cac5031", {}, {{"0068","0068"},{"0E58","0DF8"}}}},
    {36, {"589a65edaafde2d96969ee00c7c8aa4dcc8641142984ed72fe00264244114518", {}, {}}},
    {37, {"0360d0fa2566ca8ef657fe4ddd8b3aea97e8a04676167fdac7079636374aa4f7", {"000041D8"}, {{"3DF0","3D90"},{"5008","4F90"}}}},
    {39, {"2b59cbada9c2581763f77b626d618b2ad656c43da75fdebaed9073e6078fbb61", {"00009A68","0000A1A8","0000C318"}, {{"1858","1800"}}}},
    {40, {"bc9ae2f302acd0b9ed159da99daaf1e8ce43803969a98213d0932b2cb99d36df", {"00002A20","00003198"}, {{"0B68","0B20"}}}},
};
// Music Quiz reuses the SPU arithmetic and flow transforms. Its EDGE
// register layout does not match the Quiz TV viewport or decoder.
struct MusicImage { QString hash; QStringList stages; };
static const QMap<int, MusicImage> musicImages = {
    {32, {"9d87ab516c3aaab9dcb3ed87e05bee9a6dc350a0bfefc1c6cd4f8547424492d4", {"00003CA0", "000043B0", "00005B20", "00007EA0", "000081A0"}}},
    {34, {"229c7ab8f3d2b4813b21ae61a1c87e1050e8da99f0eab38915cee6c700106091", {}}},
    {35, {"bf95593d28a1f28649be9776f6ba7eb1eb53d02bd740b0378fd0aa7d2ab974a1", {"000005D0"}}},
    {37, {"884bb8695ae7730e266aaf0c9a0e3c8bb95c4f0ea94eefbea8d4036cc09ed16f", {}}},
    {41, {"7237e891054ae8db042cc605c71c0e678e13c6bc4c73ee1aba88232edf4a0a13", {"00001C60", "00002750"}}},
    {42, {"e4af14a965d7bc16505a9ea2a06369a83b1fe93676ef13e17e2240cfed80b9a1", {}}},
    {44, {"fdb05d5f78ec50d13abd73fe0c81207e87926d8eb16fe28c7383d0dd95561c3c", {}}},
};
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
