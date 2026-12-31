/* Image-local compiled calls. A miss or any non-standard guest state
 * transfers control back to the SDK, with the original call frame intact. */
#include "spu_interp.h"
extern int tv_geometry_driver;

static inline void tv_call_indirect(spu_context *ctx) {
    unsigned pc = ctx->pc;
    if (tv_geometry_driver && ctx->image_id == TV_IMAGE &&
        pc < sizeof(tv_targets)/sizeof(tv_targets[0])*4 && !(pc & 3) &&
        !ctx->policy_mode && !ctx->resident_task && !ctx->resident_ovl &&
        !ctx->module_img_a00 && !ctx->irq_saved && !ctx->irq_frame &&
        !ctx->int_enable && !spu_resident_code_owner(ctx,pc)) {
        void (*fn)(spu_context*) = tv_targets[pc/4];
        if (spu_hop_direct_ok(ctx,fn)) {
            if (tv_locals == 2 && spu_lifted_lookup(ctx,pc) != fn) abort();
            static _Thread_local int logged;
            if (!logged) {
                logged = 1;
                fprintf(stderr,"[quiztv-sync] compiled call image=%d pc=%x\n",TV_IMAGE,pc);
            }
            fn(ctx);
            return;
        }
    }
    spu_indirect_branch(ctx);
}

static inline void tv_finish_call(spu_context *ctx, uint32_t resume) {
    if (!tv_geometry_driver || g_spu_trampoline_fn || ctx->pc != resume ||
        ctx->irq_frame || ctx->irq_saved || g_spu_direct_hops <= 0) {
        spu_drain_call(ctx,resume);
        return;
    }
    /* A direct return has no pending transfer or interrupt to dispatch.
     * Preserve the SDK recursion guard even for empty drains. */
    spu_depth_guard_check(ctx);
}
