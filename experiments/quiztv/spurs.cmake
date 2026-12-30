# Keep the SDK submodule untouched. Change only the two runtime TUs in this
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
