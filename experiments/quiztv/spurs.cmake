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

function(tv_runtime relative)
    set(source "${PS3RECOMP_DIR}/${relative}")
    get_filename_component(dir "${source}" DIRECTORY)
    get_filename_component(name "${source}" NAME)
    set(output "${CMAKE_BINARY_DIR}/quiztv_${name}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" body)
    if(name STREQUAL "cellSpurs.c")
        # Give the pool the real owner without turning on the incompatible
        # full native chain ABI. The primary EDGE image in Quiz TV is 34.
        tv_replace("vm_write64(jc_ea + 0x78, spurs_ea);"
            "vm_write64(jc_ea + 0x78, spurs_ea);
            } else if (getenv(\"SPURS_JOB_LIST_WORKERS\")) {
                vm_write64(jc_ea + 0x78, spurs_ea);")
        tv_replace("atoi(selected) : 41" "atoi(selected) : 34")
        tv_replace("atoi(selected) != 41" "atoi(selected) != 34")
        tv_replace("list_image != 41" "list_image != 34")
    elseif(name STREQUAL "rsx_vulkan_backend.c")
        # A host present without a recorded draw batch repeats the prior image.
        tv_replace("__atomic_fetch_add(&s_batch.reason[reason],1,__ATOMIC_RELAXED);"
            "__atomic_fetch_add(&s_batch.reason[reason],1,__ATOMIC_RELAXED);
        if (reason == 2 && s_perf.on && getenv(\"QUIZTV_FRAME_TIMES\"))
            fprintf(stderr, \"[quiztv-frame] %llu\\n\", (unsigned long long)ps3_ft_now());")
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
    else()
        # The SDK saves and restores MXCSR around the entire job, including
        # its HALT path. Reuse that scope for all five single-precision jobs.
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
if(QUIZTV_NATIVE)
    tv_runtime(runtime/spu/spurs_job.c)
endif()
if(WIN32)
    if(PS3RECOMP_RSX_VULKAN)
        tv_runtime(libs/video/rsx_vulkan_backend.c)
    endif()
    tv_runtime(libs/video/rsx_commands.c)
    tv_runtime(libs/video/rsx_d3d12_backend.c)
endif()
