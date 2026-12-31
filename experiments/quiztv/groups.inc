// Read only adjacent published JOBLIST commands. Any other opcode,
// including SYNC, JTS and FLUSH, belongs to the normal chain walker.
static int tv_geometry_group(u32 chain, u32 pc, int index, JcGroup *g) {
    static _Thread_local int enabled = -1;
    if (enabled < 0) {
        const char *opt = jc_getenv("QUIZTV_HOST_SCHEDULE");
        const char *mixed = jc_getenv("QUIZTV_MIXED_GEOMETRY");
        const char *merge = jc_getenv("SPURS_MERGE_READY_LISTS");
        const char *image = jc_getenv("SPURS_JOB_LIST_IMAGE");
        const char *extra = jc_getenv("SPURS_JOB_LIST_EXTRA_IMAGES");
        enabled = opt && *opt == '1' && mixed && !strcmp(mixed, "1") &&
            merge && *merge == '1' && image && atoi(image) == 34 &&
            extra && (!strcmp(extra, "39") || !strncmp(extra, "39,", 3)) &&
            (jc_merge_extra_images() & (1ull << 39));
    }
    if (!enabled || index < 0 || (pc & 7) || pc < 65536) return 0;
    const char *w = jc_getenv("SPURS_JOB_LIST_WORKERS");
    const unsigned lanes = w ? (unsigned)atoi(w) : 0;
    const u64 owner = vm_read64(chain + 0x78);
    struct SpursInst *inst = owner <= UINT32_MAX ? spurs_inst_find((u32)owner) : NULL;
    if (!lanes || lanes > 5 || !inst || inst->nspus <= lanes) return 0;
    unsigned n = 0, total = 0;
    TvTask previous = {0};
    for (; n < 32 && pc <= 0xdffffff8u; ++n, pc += 8) {
        const u64 cmd = vm_read64(pc);
        const u64 list = cmd & ~7ull;
        if ((cmd & 7) != 6 || list < 65536 || list > 0xdffffff0u) break;
        const u32 count = vm_read32((u32)list), stride = vm_read32((u32)list+4);
        const u64 first = vm_read64((u32)list+8);
        if (!count || count > 256-total || count+total > INT32_MAX-(unsigned)index ||
            stride < 64 || stride > 256 || (stride & 15) ||
            first < 65536 || first > 0xdfffffffull || (first & 15)) break;
        const u64 end = first + count*stride;
        if (end > 0xe0000000ull) break;
        unsigned j = 0;
        for (; j < n; ++j) {
            const SpursPoolRange *r = g->ranges+j;
            if (first < (u64)r->first + r->count*r->stride && r->first < end) break;
        }
        if (j != n) break;
        const unsigned flags = (unsigned)vm_read64((u32)first) & 7;
        for (j = 0; j < count; ++j) {
            TvTask task = {.ea = (u32)first+j*stride};
            if ((vm_read64(task.ea) & 7) != flags || !tv_describe(&task, &previous)) break;
            previous = task;
        }
        if (j != count) break;
        g->ranges[n] = (SpursPoolRange){(u32)first, stride, count, index+(int)total};
        total += count;
    }
    if (total < 2) return 0;
    g->owner = (u32)owner;
    g->nspus = inst->nspus;
    g->workers = lanes;
    g->range_count = g->lists = n;
    g->jobs = total;
    return 1;
}
