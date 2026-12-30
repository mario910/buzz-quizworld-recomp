# The pinned SDK already recognizes the job-manager LS in its resolver.
# Mark only transfers owned by its outer drain. A nested call, IRQ or an
# unsupported host ABI must keep the original non-local exit.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PS3RECOMP_DIR}/runtime/spu/spu_context.h")
file(READ "${PS3RECOMP_DIR}/runtime/spu/spu_context.h" context)
string(FIND "${context}" "#define SPU_DRAIN(ctx)" start)
string(SUBSTRING "${context}" ${start} -1 tail)
string(FIND "${tail}" "} while (0)" stop)
math(EXPR length "${stop}+11")
string(SUBSTRING "${tail}" 0 ${length} drain)
set(original "${body}")
set(body "${drain}")
tv_replace("_tf(ctx);" [=[buzz_spu_mark_dispatch(ctx,_tf); \
            _tf(ctx); \
            buzz_spu_clear_dispatch(ctx);]=])
set(body "#include \"${root}/port/spu_job_return.h\"\n#undef SPU_DRAIN\n${body}\n${original}")
tv_replace("    const uint64_t fpcr_outer = spu_float_mode_enter();
    int halted = 0;" [=[    const uint64_t fpcr_outer = spu_float_mode_enter();
    int halted = 0;
    volatile buzz_spu_job_frame job_frame = {ctx,buzz_spu_job_current,0,0};
    if (buzz_spu_job_return_enabled) buzz_spu_job_current = &job_frame;]=])
tv_replace("void spu_indirect_branch(spu_context* ctx)\n{"
    "void spu_indirect_branch(spu_context* ctx)\n{\n    const int direct_return = buzz_spu_job_return_enabled && buzz_spu_take_dispatch(ctx);")
tv_replace("        spu_halt(ctx);
        return;
    }
    /* Branch into high LS" [=[        if ((ctx->image_id != 34 && ctx->image_id != 39) ||
            !buzz_spu_complete_job_return(ctx, direct_return)) spu_halt(ctx);
        return;
    }
    /* Branch into high LS]=])
tv_replace("    yz_lockstep_unregister(ctx);" [=[    if (buzz_spu_job_return_enabled) {
        if (job_frame.completed) {
            static _Thread_local unsigned seen;
            unsigned bit = ctx->image_id == 34 ? 1 : 2;
            if (!(seen & bit)) {
                seen |= bit;
                fprintf(stderr,"[quiztv-sync] native geometry completion image=%d\n",ctx->image_id);
            }
            buzz_spu_restore_job_fp(s_spu_halt_env);
            halted = 1;
        }
        buzz_spu_job_current = job_frame.parent;
    }
    yz_lockstep_unregister(ctx);]=])
