// Guest-independent wrappers for the checked Quiz TV code transformations.
static QString regionCode(const QString &init, const QString &local, const QString &flush, const QString &block, const QString &job, const QString &line) {
    return QStringLiteral(R"tv(
    {
        spu_context *shadow = NULL;
        const int run_fast = tv_locals && BUZZ_NATIVE_FP_MODE == 1;
        if (run_fast && tv_locals == 2) {
            static _Atomic int checked;
            if (!atomic_exchange(&checked, 1)) shadow = tv_clone(ctx);
        }
        if (run_fast) {
)tv") + init + QStringLiteral(R"tv(
)tv") + local + QStringLiteral(R"tv(
)tv") + flush + QStringLiteral(R"tv(
        }
        if (!run_fast || shadow) {
            spu_context *live = ctx;
            if (shadow) ctx = shadow;
)tv") + block + QStringLiteral(R"tv(
            ctx = live;
            if (shadow) tv_check(live, shadow, )tv") + job + QStringLiteral(R"tv(, )tv") + line + QStringLiteral(R"tv();
        }
    })tv");
}

static QString taskCode(const QString &body, const QString &init, const QString &local, const QString &flush, const QString &entry) {
    return QStringLiteral(R"tv(
static void tv_task_reference(spu_context* ctx) {
)tv") + body + QStringLiteral(R"tv(
}
#define BUZZ_NATIVE_FP_MODE 1
#include "native_image40_fp.h"
#include "locals.h"
static void tv_task_native(spu_context* ctx) {
    unsigned saved = _mm_getcsr();
    _mm_setcsr(saved | 0xe040);
)tv") + init + QStringLiteral(R"tv(
)tv") + local + QStringLiteral(R"tv(
)tv") + flush + QStringLiteral(R"tv(
    _mm_setcsr(saved);
}
#undef spu_fa
#undef spu_fs
#undef spu_fm
#undef spu_fma
#undef spu_fms
#undef spu_fnms
extern int tv_jobs_enabled;
)tv") + entry + QStringLiteral(R"tv(
    if (!tv_locals || !tv_jobs_enabled) tv_task_reference(ctx);
    else {
        static _Thread_local unsigned seen;
        spu_context* shadow = NULL;
        if (tv_locals == 2 && seen < 32) shadow = tv_clone(ctx);
        tv_task_native(ctx);
        if (!seen) fprintf(stderr,"[tv-task] native 204F8 enabled\n");
        if (seen < 32) ++seen;
        if (shadow) {
            tv_task_reference(shadow);
            tv_check(ctx,shadow,7,0x204F8);
        }
    }
)tv");
}

static QString packetCall(const QString &name, const QString &block) {
    return QStringLiteral(R"tv(    if (tv_packets_enabled()) {
        )tv") + name + QStringLiteral(R"tv((ctx);
        TV_PACKET_HIT()tv") + name + QStringLiteral(R"tv();
    } else {
)tv") + block + QStringLiteral(R"tv(
    }
)tv");
}

static QString viewportCode(const QString &startPc, const QString &code, const QString &endPc) {
    return QStringLiteral(R"tv(
extern int tv_cull(spu_context*,const u128*);
static int tv_pair(spu_context* ctx,u128 mode) {
    if (mode._u32[0]<1 || mode._u32[0]>3) return 0;
    u128 r[128];
    r[38]=r[3]=ctx->gpr[3];
    r[80]=mode;
    goto viewport_)tv") + startPc + QStringLiteral(R"tv(;
)tv") + code + QStringLiteral(R"tv(
viewport_)tv") + endPc + QStringLiteral(R"tv(:
    return tv_cull(ctx,r);
}
)tv");
}

static QString pairCall(const QString &mode, const QString &last) {
    return QStringLiteral(R"tv(
        if (tv_geometry_driver && tv_locals && BUZZ_NATIVE_FP_MODE == 1 &&
            !ctx->irq_frame && !ctx->irq_saved && tv_pair(ctx,spu_shlqbyi(ctx->gpr[)tv") + mode + QStringLiteral(R"tv(],4))) {
            ctx->gpr[0]=spu_link(0x)tv") + last + QStringLiteral(R"tv();
            ctx->pc=0x)tv") + last + QStringLiteral(R"tv(;
            goto tv_pair_done;
        }
)tv");
}

static QString stageCode(const QString &name, const QString &selector, const QString &reference, const QString &implementations, const QString &dispatch, const QString &pc, const QString &job) {
    return QStringLiteral(R"tv(
static __attribute__((noinline)) void )tv") + name + QStringLiteral(R"tv(_reference(spu_context* ctx, unsigned start) {
)tv") + selector + QStringLiteral(R"tv(
)tv") + reference + QStringLiteral(R"tv(
}
)tv") + implementations + QStringLiteral(R"tv(
static inline void )tv") + name + QStringLiteral(R"tv(_native(spu_context* ctx, unsigned start) {
    )tv") + dispatch + QStringLiteral(R"tv(
}
static void flow_)tv") + pc + QStringLiteral(R"tv((spu_context* ctx, unsigned start) {
    if (!tv_jobs_enabled || !tv_locals || BUZZ_NATIVE_FP_MODE != 1) {
        )tv") + name + QStringLiteral(R"tv(_reference(ctx,start);
        return;
    }
    if (tv_locals == 2) {
        static _Atomic unsigned checks;
        if (atomic_fetch_add(&checks,1) < 64) {
            spu_context *copy=tv_clone(ctx);
            void (*saved)(spu_context*)=g_spu_trampoline_fn;
            )tv") + name + QStringLiteral(R"tv(_reference(copy,start);
            void (*expected)(spu_context*)=g_spu_trampoline_fn;
            g_spu_trampoline_fn=saved;
            )tv") + name + QStringLiteral(R"tv(_native(ctx,start);
            if (ctx->pc!=copy->pc || ctx->steps!=copy->steps || expected!=g_spu_trampoline_fn ||
                memcmp(ctx->gpr,copy->gpr,sizeof(ctx->gpr)) || memcmp(ctx->ls,copy->ls,SPU_LS_SIZE)) {
                fprintf(stderr,"[quiztv-stage] MISMATCH )tv") + job + QStringLiteral(R"tv(/)tv") + pc + QStringLiteral(R"tv( entry=%x\n",start);
                abort();
            }
            free(copy);
            fprintf(stderr,"[quiztv-stage] verified )tv") + job + QStringLiteral(R"tv(/)tv") + pc + QStringLiteral(R"tv( entry=%x\n",start);
            return;
        }
    }
    )tv") + name + QStringLiteral(R"tv(_native(ctx,start);
}
)tv");
}

static QString pairDispatch(const QString &job, const QString &pc, const QString &name) {
    return QStringLiteral(R"tv(if (tv_skin_simd) {
        static _Thread_local int seen;
        if (!seen) {
            seen = 1;
            if (getenv("QUIZTV_FRAME_PROFILE")) fprintf(stderr,"[tv-skin] )tv") + job + QStringLiteral(R"tv(/)tv") + pc + QStringLiteral(R"tv(\n");
        }
        )tv") + name + QStringLiteral(R"tv(_paired(ctx,start);
    } else )tv");
}

static QString variantCode(const QString &name, const QString &suffix, const QString &init, const QString &selector, const QString &body, const QString &flush) {
    return QStringLiteral(R"tv(
static __attribute__((noinline)) void )tv") + name + QStringLiteral(R"tv(_)tv") + suffix + QStringLiteral(R"tv((spu_context* ctx, unsigned start) {
)tv") + init + QStringLiteral(R"tv(
)tv") + selector + QStringLiteral(R"tv(
)tv") + body + QStringLiteral(R"tv(
link:
    ctx->pc=ctx->gpr[0]._u32[0];
    if (!ctx->host_depth) g_spu_trampoline_fn=spu_indirect_branch;
commit:
)tv") + flush + QStringLiteral(R"tv(
}
)tv");
}
