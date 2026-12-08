# Add the port's bounded-loop accounting beside the pinned drain's private
# history buffers. Do not modify or fork the SDK's execution context ABI.
set(sdk_drain "${PS3RECOMP_DIR}/runtime/spu/spu_drain.c")
set(pure_loop_runtime "${CMAKE_CURRENT_SOURCE_DIR}/spu_pure_loop_runtime.inc")
set(patched_drain "${CMAKE_CURRENT_BINARY_DIR}/buzz_spu_drain.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${sdk_drain}" "${pure_loop_runtime}")
file(READ "${sdk_drain}" drain_text)
string(REPLACE "\r\n" "\n" drain_text "${drain_text}")
foreach(anchor IN ITEMS "static _Thread_local uint32_t t_recent[32];" "static int spu_launch_check_slow(void)" "static int spu_launch_no_ls0(void)")
    string(FIND "${drain_text}" "${anchor}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "Pure-loop accounting no longer matches the pinned SPU drain")
    endif()
endforeach()
# These private fields are read together on every SPU block. Keep them in one
# TLS object so Android resolves one address instead of two dynamic TLS slots.
# Public trampoline/history symbols and all hook semantics remain unchanged.
set(history_fields "static _Thread_local uint32_t t_recent[32];\nstatic _Thread_local uint32_t t_recent_n;")
string(FIND "${drain_text}" "${history_fields}" history_found)
if(history_found EQUAL -1)
    message(FATAL_ERROR "SPU private history layout no longer matches the SDK")
endif()
string(REPLACE "${history_fields}" "static _Thread_local struct { uint32_t recent[32]; uint32_t count; } buzz_drain_history;\n#define t_recent buzz_drain_history.recent\n#define t_recent_n buzz_drain_history.count" drain_text "${drain_text}")
# Android loads libmain with dlopen, so each _Thread_local access goes through
# the linker's dynamic TLS resolver. Resolve the drain's per-thread trampoline
# slot and history buffer once per spu_drain_call. Same variables, same thread.
foreach(anchor IN ITEMS
        "static inline void spu_step_hooks(spu_context* ctx, void* fn)\n{"
        "    t_recent[t_recent_n++ & 31] = (uint32_t)ctx->pc & SPU_LS_MASK;\n    if (g_spu_stack_reset_n)"
        "/* The same hooks for SPU_DRAIN"
        "void spu_drain_call(spu_context* ctx, uint32_t return_pc)\n{\n    if (__atomic_load_n(&g_spu_direct, __ATOMIC_RELAXED) < 0) spu_direct_init();\n    spu_depth_guard(ctx);"
        "#undef SPU_DRAIN_POP_IRQ\n}")
    string(FIND "${drain_text}" "${anchor}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "Drain TLS caching no longer matches the pinned SPU drain")
    endif()
endforeach()
string(REPLACE "static inline void spu_step_hooks(spu_context* ctx, void* fn)\n{"
    "static inline void spu_step_hooks_at(spu_context* ctx, void* fn, uint32_t* recent, uint32_t* recent_n)\n{"
    drain_text "${drain_text}")
string(REPLACE "    t_recent[t_recent_n++ & 31] = (uint32_t)ctx->pc & SPU_LS_MASK;\n    if (g_spu_stack_reset_n)"
    "    recent[(*recent_n)++ & 31] = (uint32_t)ctx->pc & SPU_LS_MASK;\n    if (g_spu_stack_reset_n)"
    drain_text "${drain_text}")
string(REPLACE "/* The same hooks for SPU_DRAIN"
    "static inline void spu_step_hooks(spu_context* ctx, void* fn)\n{\n    spu_step_hooks_at(ctx, fn, t_recent, &t_recent_n);\n}\n\n/* The same hooks for SPU_DRAIN"
    drain_text "${drain_text}")
string(REPLACE "void spu_drain_call(spu_context* ctx, uint32_t return_pc)\n{\n    if (__atomic_load_n(&g_spu_direct, __ATOMIC_RELAXED) < 0) spu_direct_init();\n    spu_depth_guard(ctx);"
    "void spu_drain_call(spu_context* ctx, uint32_t return_pc)\n{\n    if (__atomic_load_n(&g_spu_direct, __ATOMIC_RELAXED) < 0) spu_direct_init();\n    void (**const buzz_tramp)(spu_context*) = &g_spu_trampoline_fn;\n    uint32_t* const buzz_recent = t_recent;\n    uint32_t* const buzz_recent_n = &t_recent_n;\n#define g_spu_trampoline_fn (*buzz_tramp)\n#define spu_step_hooks(c, f) spu_step_hooks_at((c), (f), buzz_recent, buzz_recent_n)\n    spu_depth_guard(ctx);"
    drain_text "${drain_text}")
string(REPLACE "#undef SPU_DRAIN_POP_IRQ\n}"
    "#undef SPU_DRAIN_POP_IRQ\n#undef g_spu_trampoline_fn\n#undef spu_step_hooks\n}"
    drain_text "${drain_text}")
file(READ "${pure_loop_runtime}" pure_loop_text)
file(CONFIGURE OUTPUT "${patched_drain}" CONTENT "${drain_text}\n${pure_loop_text}" @ONLY)
get_target_property(sdk_sources ps3recomp_runtime SOURCES)
list(REMOVE_ITEM sdk_sources "${sdk_drain}")
set_property(TARGET ps3recomp_runtime PROPERTY SOURCES "${sdk_sources}")
target_sources(ps3recomp_runtime PRIVATE "${patched_drain}")
set_source_files_properties("${patched_drain}" TARGET_DIRECTORY ps3recomp_runtime PROPERTIES
    INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/runtime/spu")
