# Keep the SDK submodule untouched. Change only the runtime files in this
# experiment. Refuse ambiguous anchors when the SDK is updated.
function(tv_replace from to)
    string(FIND "${body}" "${from}" first)
    string(FIND "${body}" "${from}" last REVERSE)
    if(first LESS 0 OR NOT first EQUAL last)
        message(FATAL_ERROR "Review Quiz TV adapter for ${source}: ${from}")
    endif()
    string(REPLACE "${from}" "${to}" body "${body}")
    set(body "${body}" PARENT_SCOPE)
endfunction()

set(tv_host_schedule OFF)
if(WIN32 AND PS3RECOMP_RSX_VULKAN AND (QUIZTV_NATIVE OR brain_fp OR music_fp))
    set(tv_host_schedule ON)
endif()

function(tv_runtime relative)
    set(source "${PS3RECOMP_DIR}/${relative}")
    get_filename_component(dir "${source}" DIRECTORY)
    get_filename_component(name "${source}" NAME)
    set(output "${CMAKE_BINARY_DIR}/quiztv_${name}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" body)
    if(tv_host_schedule)
        include("${CMAKE_CURRENT_LIST_DIR}/schedule.cmake")
    endif()
    include("${CMAKE_CURRENT_LIST_DIR}/sync.cmake")
    if(name STREQUAL "sys_timer.c")
        if(brain_fp)
            string(PREPEND body "#define TV_BRAIN_COMPLETION 1\n")
        elseif(NOT QUIZTV_NATIVE)
            string(PREPEND body "#define TV_NO_COMPLETION 1\n")
        endif()
        tv_replace("int64_t sys_timer_usleep(ppu_context* ctx)\n{" [=[#include "poll.h"
#include "ready.h"
int64_t sys_timer_usleep(ppu_context* ctx)
{]=])
        tv_replace("    /* Registered wait sites (sys_timer_register_usleep_wait):"
            "    if (!usec && ctx->lr == 0x000A384Cu) tv_poll_wait(ctx->gpr[30]);\n    /* Registered wait sites (sys_timer_register_usleep_wait):")
        tv_replace("        if(ps3_short_sleep_spin(usec,s_qpc_freq.QuadPart,s_short_spin_us))return CELL_OK;" [=[        if (usec == 10 && s_short_spin_us >= 10 && !s_wait_site_n && vm_base) {
            static _Thread_local int enabled = -1, profile;
            if (enabled < 0) {
                const char *opt = getenv("QUIZTV_COMPLETION_POLL");
                enabled = opt && *opt == '1';
                profile = getenv("QUIZTV_FRAME_PROFILE") != NULL;
            }
            if (enabled) {
                const TvCompletion c = tv_completion((uint32_t)ctx->lr, ctx->gpr[0],
                    ctx->gpr[10], ctx->gpr[30], ppu_vm_size);
                if (c.width) {
                    LARGE_INTEGER start, t;
                    QueryPerformanceCounter(&start);
                    int ready;
                    do {
                        ready = tv_completion_ready(vm_base, c);
                        if (ready) break;
                        for (unsigned i=0; i<8; ++i) YieldProcessor();
                        QueryPerformanceCounter(&t);
                    } while (t.QuadPart-start.QuadPart < s_qpc_freq.QuadPart/100000);
                    if (profile) {
                        static _Thread_local unsigned polls, hits;
                        hits += ready;
                        if (!(polls++ & 65535))
                            fprintf(stderr,"[tv-ready] polls=%u hits=%u lr=%08x\n",
                                    polls,hits,(uint32_t)ctx->lr);
                    }
                    return CELL_OK;
                }
            }
        }
        if(ps3_short_sleep_spin(usec,s_qpc_freq.QuadPart,s_short_spin_us))return CELL_OK;]=])
        set_property(SOURCE "${output}" TARGET_DIRECTORY ps3recomp_runtime APPEND PROPERTY
            COMPILE_OPTIONS "-I${CMAKE_CURRENT_LIST_DIR}")
    elseif(name STREQUAL "sys_event.c")
        # Music's main PPU retries this one-millisecond event wait until
        # completion. Spurious wakeups must not restart the whole timeout.
        tv_replace("        DWORD ms = (DWORD)(timeout_us / 1000);
        while (!flag_check(f->pattern, bitpat, mode) && f->active) {
            if (!SleepConditionVariableCS(&f->cv, &f->lock, ms)) {
                if (GetLastError() == ERROR_TIMEOUT) {" [=[        DWORD ms = (DWORD)(timeout_us / 1000);
        const int music_wait = ctx->lr == 0x005ACEA8u && timeout_us == 1000 &&
            bitpat == 1 && mode == SYS_EVENT_FLAG_WAIT_AND;
        const int64_t deadline = music_wait ? lv2_usec_deadline(timeout_us) : 0;
        while (!flag_check(f->pattern, bitpat, mode) && f->active) {
            if (music_wait) ms = evt_ms_until(deadline);
            if ((music_wait && !ms) || !SleepConditionVariableCS(&f->cv, &f->lock, ms)) {
                if ((music_wait && !ms) || GetLastError() == ERROR_TIMEOUT) {
                    if (music_wait && (flag_check(f->pattern, bitpat, mode) ||
                                       !lv2_deadline_passed(deadline))) continue;]=])
    elseif(name STREQUAL "spu_channels.c")
        include("${CMAKE_CURRENT_LIST_DIR}/completion.cmake")
    elseif(name STREQUAL "cellSpurs.c")
        # Give the pool the real owner without turning on the incompatible
        # full native chain ABI. The primary EDGE image in Quiz TV is 34.
        tv_replace("vm_write64(jc_ea + 0x78, spurs_ea);"
            "vm_write64(jc_ea + 0x78, spurs_ea);
            } else if (getenv(\"SPURS_JOB_LIST_WORKERS\")) {
                vm_write64(jc_ea + 0x78, spurs_ea);")
        tv_replace("    if (!instance || instance->nspus <= (unsigned)workers) return 0;" [=[    if (instance) {
        static _Thread_local int reported;
        if (!reported) {
            reported = 1;
            if (getenv("QUIZTV_FRAME_PROFILE"))
                fprintf(stderr, "[tv-pool] virtual=%u requested=%d\n", instance->nspus, workers);
        }
    }
    if (!instance || instance->nspus <= (unsigned)workers) return 0;]=])
        tv_replace("atoi(selected) : 41" "atoi(selected) : 34")
        tv_replace("atoi(selected) != 41" "atoi(selected) != 34")
        tv_replace("list_image != 41" "list_image != 34")
    elseif(name STREQUAL "rsx_vulkan_backend.c")
        include("${CMAKE_CURRENT_LIST_DIR}/fences.cmake")
        # Reuse the SDK's split present and fence ownership rules. Join
        # the previous window submission before starting another copy.
        tv_replace("static void vk_present_thread_drain(void);"
            "static void vk_present_thread_drain(void);
static PTP_WORK tv_present_work;
static VOID CALLBACK tv_finish(PTP_CALLBACK_INSTANCE instance, PVOID arg, PTP_WORK work)
{
    (void)instance; (void)arg; (void)work;
    rsx_vulkan_backend_present_finish();
}")
        tv_replace("static void vk_present_thread_drain(void)\n{\n#ifndef _WIN32"
            "static void vk_present_thread_drain(void)\n{\n#ifdef _WIN32
    if (tv_present_work) WaitForThreadpoolWorkCallbacks(tv_present_work,FALSE);
#else")
        tv_replace("    vk_present_thread_drain();"
            "    vk_present_thread_drain();
    if (tv_present_work) { CloseThreadpoolWork(tv_present_work); tv_present_work = NULL; }")
        tv_replace("static int vk_present_thread_enabled(void)\n{\n#ifdef _WIN32\n    return 0;"
            "static int vk_present_thread_enabled(void)\n{\n#ifdef _WIN32
    return tv_present_work && s_batch.async_ready;")
        tv_replace("void rsx_vulkan_backend_present(void)\n{\n#ifndef _WIN32"
            "void rsx_vulkan_backend_present(void)\n{\n#ifdef _WIN32
    if (s_vk.device && s_vk.eng_active && s_batch.async_ready) {
        const char* setting = getenv(\"QUIZTV_PRESENT_THREAD\");
        if (!tv_present_work && setting && !strcmp(setting,\"1\")) {
            tv_present_work = CreateThreadpoolWork(tv_finish,NULL,NULL);
            if (tv_present_work) VK_LOG(\"Quiz TV split present enabled\\n\");
        }
        if (tv_present_work) {
            rsx_vulkan_backend_present_begin();
            SubmitThreadpoolWork(tv_present_work);
            return;
        }
    }
#else")
        # Resolve the scanout first. Submit the new batch before joining
        # the previous window blit. The copy command buffer remains serial.
        tv_replace("    vk_eng_obj* o = vk_eng_get(surface, VK_ENG_COLOR);
    vk_mutex_lock(&s_vk.present_mu);
    VkCommandBuffer cb = vk_present_record_begin();" [=[    vk_eng_obj* o = vk_eng_get(surface, VK_ENG_COLOR);
    if (s_vk.present_split && tv_present_work) {
        const char* early = getenv("QUIZTV_EARLY_SUBMIT");
        if ((!early || strcmp(early, "0")) && s_batch.recording) {
            if (vk_batch_flush_as(2)) return;
            static int logged;
            if (!logged) { logged=1; VK_LOG("Quiz TV early submission enabled\n"); }
        }
        vk_present_thread_drain();
    }
    vk_mutex_lock(&s_vk.present_mu);
    VkCommandBuffer cb = vk_present_record_begin();]=])
        tv_replace("!s_title_dirty)" "!__atomic_load_n(&s_title_dirty,__ATOMIC_ACQUIRE))")
        tv_replace("s_title_dirty = 1;" "__atomic_store_n(&s_title_dirty,1,__ATOMIC_RELEASE);")
        tv_replace("if(s_title_dirty&&s_vk.window){SetWindowTextA(s_vk.window,s_title_text);s_title_dirty=0;}"
            "if(__atomic_load_n(&s_title_dirty,__ATOMIC_ACQUIRE)&&s_vk.window){
        SetWindowTextA(s_vk.window,s_title_text);
        __atomic_store_n(&s_title_dirty,0,__ATOMIC_RELEASE);
    }")
        # A host present without a recorded draw batch repeats the prior image.
        tv_replace("__atomic_fetch_add(&s_batch.reason[reason],1,__ATOMIC_RELAXED);"
            "__atomic_fetch_add(&s_batch.reason[reason],1,__ATOMIC_RELAXED);
        if (reason == 2 && s_perf.on && getenv(\"QUIZTV_FRAME_TIMES\"))
            fprintf(stderr, \"[quiztv-frame] %llu\\n\", (unsigned long long)ps3_ft_now());")
        if(tv_host_schedule)
            tv_replace("            fprintf(stderr, \"[quiztv-frame] %llu\\n\", (unsigned long long)ps3_ft_now());" [=[        {
            extern int tv_edge_regions;
            static int compare = -1;
            static unsigned frame;
            if (compare < 0) {
                const char *opt = getenv("QUIZTV_EDGE_BENCH");
                compare = opt && !strcmp(opt, "1");
            }
            const unsigned long long now = ps3_ft_now();
            if (compare) {
                // Every order occurs once per cycle. The first three frames
                // in each block are warmup for the queued SPU and RSX work.
                static const unsigned char order[] = {0,1,2, 1,2,0, 2,0,1, 0,2,1, 2,1,0, 1,0,2};
                if (!(frame % 12)) {
                    int next = order[(frame / 12) % sizeof(order)];
                    __atomic_store_n(&tv_edge_regions, next, __ATOMIC_RELAXED);
                    fprintf(stderr, "[edge-block] %u %d\n", frame, next);
                }
                ++frame;
            }
            fprintf(stderr, "[quiztv-frame] %llu\n", now);
        }]=])
        endif()
        # Re-arm a successful sparse capture only when explicitly requested.
        tv_replace("s_vk.dump_once_deadline = 0;"
            "s_vk.dump_once_deadline = ok && getenv(\"QUIZTV_SAMPLE_FRAMES\")
                ? ps3_ft_now() + 3000000000ull : 0;")
    elseif(name STREQUAL "rsx_commands.c")
        tv_replace("state->stencil_mask = 0xFF;" "state->stencil_mask = 0xFFFF;")
        tv_replace("state->stencil_mask = data;"
            "state->stencil_mask = (state->stencil_mask & 0xff00u) | (data & 255u);")
        tv_replace("if (method == NV4097_SET_STENCIL_FUNC_MASK) {"
            "if (method == 0x032cu) { /* SET_STENCIL_MASK */
        state->stencil_mask = (state->stencil_mask & 255u) | ((data & 255u) << 8);
        state->stencil_dirty = 1;
        return 0;
    }
    if (method == NV4097_SET_STENCIL_FUNC_MASK) {")
    elseif(name STREQUAL "rsx_d3d12_backend.c")
        tv_replace("u32 depth_key;" "u32 stencil_key, stencil_ref;
    u32 depth_key;")
        tv_replace("u32 depth;
    int nrt;" "u32 depth, stencil_key;
    int nrt;")
        tv_replace("s_d3d.vp_fp[i].depth == depth &&"
            "s_d3d.vp_fp[i].depth == depth && s_d3d.vp_fp[i].stencil_key == dr->stencil_key &&")
        tv_replace("s_d3d.vp_fp[s_d3d.vp_fp_n].depth   = depth;"
            "s_d3d.vp_fp[s_d3d.vp_fp_n].depth = depth;
    s_d3d.vp_fp[s_d3d.vp_fp_n].stencil_key = dr->stencil_key;")
        tv_replace("pd.DepthStencilState.DepthFunc = (D3D12_COMPARISON_FUNC)rsx_depth_comparison(depth);
    pd.DepthStencilState.StencilEnable = FALSE;"
            "pd.DepthStencilState.DepthFunc = (D3D12_COMPARISON_FUNC)rsx_depth_comparison(depth);
    tv_set_stencil(&pd.DepthStencilState, dr->stencil_key);")
        tv_replace("dr->zeta_raw=st->surface_zeta_offset;"
            "dr->stencil_key=tv_stencil_key(st);
    dr->stencil_ref=st->stencil_ref & 255;
    dr->zeta_raw=st->surface_zeta_offset;")
        tv_replace("s_d3d.cmd_list->lpVtbl->DrawInstanced(s_d3d.cmd_list,
                    dr->vertex_count" "if (dr->stencil_key)
                    s_d3d.cmd_list->lpVtbl->OMSetStencilRef(s_d3d.cmd_list,dr->stencil_ref);
                s_d3d.cmd_list->lpVtbl->DrawInstanced(s_d3d.cmd_list,
                    dr->vertex_count")
        tv_replace("} VPFPEntry;" "} VPFPEntry;
#include \"${CMAKE_CURRENT_FUNCTION_LIST_DIR}/stencil.inc\"")
    elseif(name STREQUAL "spurs_job.c")
        include("${CMAKE_CURRENT_LIST_DIR}/staging.cmake")
        # The SDK saves and restores MXCSR around the entire job, including
        # its HALT path. Reuse that scope for the selected Quiz TV jobs.
        tv_replace("native_rtz = image_id == SPU_NATIVE_RTZ_IMAGE;"
            "extern int quiztv_native_rtz(int);
    native_rtz = quiztv_native_rtz(image_id);")
        string(PREPEND body "#define SPU_NATIVE_RTZ_IMAGE 1\n")
    endif()
    file(CONFIGURE OUTPUT "${output}" CONTENT "${body}" @ONLY)
    get_target_property(sources ps3recomp_runtime SOURCES)
    if(NOT source IN_LIST sources)
        message(FATAL_ERROR "Missing SDK source ${source}")
    endif()
    list(REMOVE_ITEM sources "${source}")
    set_property(TARGET ps3recomp_runtime PROPERTY SOURCES "${sources}")
    target_sources(ps3recomp_runtime PRIVATE "${output}")
    set_source_files_properties("${output}" TARGET_DIRECTORY ps3recomp_runtime
        PROPERTIES INCLUDE_DIRECTORIES "${dir}")
endfunction()

tv_runtime(libs/spurs/cellSpurs.c)
if(tv_host_schedule)
    tv_runtime(runtime/spu/spurs_job_pool.c)
    if(music_fp)
        tv_runtime(runtime/syscalls/sys_event.c)
    endif()
endif()
tv_runtime(runtime/spu/spurs_chain_worker.c)
if(QUIZTV_NATIVE OR brain_fp OR music_fp)
    tv_runtime(runtime/spu/spurs_job.c)
endif()
if(WIN32)
    if(PS3RECOMP_RSX_VULKAN)
        tv_runtime(libs/video/rsx_vulkan_backend.c)
    endif()
    tv_runtime(libs/video/rsx_commands.c)
    tv_runtime(libs/video/rsx_d3d12_backend.c)
endif()
