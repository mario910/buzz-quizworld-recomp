if(name STREQUAL "cellSpurs.c")
    if(music_fp)
        string(PREPEND body "#define TV_SCHEDULE_MUSIC 1\n")
    endif()
    tv_replace("static void jc_pool_job(u32 job, int index, u32 stride, u32 chain)"
        "#include \"${CMAKE_CURRENT_LIST_DIR}/schedule.h\"
#include \"${CMAKE_CURRENT_LIST_DIR}/dispatch.inc\"
static void jc_pool_job(u32 job, int index, u32 stride, u32 chain)")
    if(QUIZTV_NATIVE OR brain_fp)
        tv_replace("static int jc_plan_group(u32 chain, u32 pc, int first_index, JcGroup* group)
{" "#include \"${CMAKE_CURRENT_LIST_DIR}/groups.inc\"
static int jc_plan_group(u32 chain, u32 pc, int first_index, JcGroup* group)
{
    if (tv_geometry_group(chain, pc, first_index, group)) return 1;")
    endif()
elseif(name STREQUAL "spurs_job_pool.c")
    tv_replace("typedef struct Batch {" "#include \"${CMAKE_CURRENT_LIST_DIR}/schedule.h\"
extern spurs_pool_job_fn tv_pool_entry(void);
extern int tv_describe(TvTask *, const TvTask *);
extern void tv_dispatch(const TvTask *, uint32_t);
typedef struct Batch {")
    tv_replace("    SpursPoolRange range_buf[32];" "    SpursPoolRange range_buf[32];
    TvStage *stage;
    CONDITION_VARIABLE owner_ready;")
    # One owner per stack batch. The shared condition is only needed by
    # shutdown, which holds admission and waits for the last batch.
    tv_replace("    --pool.active_batches;
    queue_broadcast(&done_ready);" "    WakeConditionVariable(&batch->owner_ready);
    if (!--pool.active_batches) queue_broadcast(&done_ready);")
    tv_replace("    while (!batch.finished)
        queue_wait(&done_ready);" "    while (!batch.finished)
        queue_wait(&batch.owner_ready);")
    tv_replace("    queue_lock();
    enqueue(&batch);" "    InitializeConditionVariable(&batch.owner_ready);
    queue_lock();
    enqueue(&batch);")
    tv_replace("static void enqueue(Batch* batch)" [=[static unsigned tv_prepare(Batch *b, const SpursPoolRange *ranges, unsigned nr, unsigned count)
{
    if (!b->stage) return count;
    unsigned tickets = tv_plan(b->stage, ranges, nr, count, pool.workers, tv_describe);
    if (!tickets) return count;
    static _Thread_local unsigned jobs, stages;
    jobs += count;
    if (!(stages++ & 16383) && getenv("QUIZTV_FRAME_PROFILE"))
        fprintf(stderr, "[tv-host] stages=%u jobs=%u tickets=%u count=%u\n", stages, jobs, tickets, count);
    return tickets;
}

static void enqueue(Batch* batch)]=])
    tv_replace("        queue_lock();
        if (ranges) {" "        if (ranges) count = tv_prepare(batch, batch->range_buf, ranges, count);
        queue_lock();
        if (ranges) {")
    tv_replace("        execute(batch, index);" [=[        if (batch->stage && batch->stage->count) {
            const TvTask *task;
            while ((task = tv_take(batch->stage))) tv_dispatch(task, batch->chain);
        } else execute(batch, index);]=])
    tv_replace("    queue_lock();
    enqueue(&batch);" [=[    static _Thread_local int host = -1;
    if (host < 0) {
        const char *opt = getenv("QUIZTV_HOST_SCHEDULE");
        host = opt && *opt == '1';
    }
    TvStage stage;
    if (host && !pool.dynamic && !pool.caller_help && run == tv_pool_entry()) {
        batch.stage = &stage;
        batch.count = batch.remaining = tv_prepare(&batch, ranges, range_count, count);
    }
    queue_lock();
    enqueue(&batch);]=])
endif()
