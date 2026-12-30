# The hot resident task is separate from the SPURS job images. Restrict
# native FP to its audited leaf and retain all SDK branches and hooks.
function(tv_task)
    set(dir "${SPU_DIR}/spu_0007_at_006B3D00")
    set(source "${dir}/spu_recomp.c")
    set(generator "${CMAKE_CURRENT_LIST_DIR}/task.py")
    set(output "${CMAKE_BINARY_DIR}/quiztv_task.c")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}" "${generator}")
    execute_process(COMMAND "${Python3_EXECUTABLE}" -B "${generator}" "${source}" "${output}"
                    COMMAND_ERROR_IS_FATAL ANY)
    set_source_files_properties("${source}" PROPERTIES HEADER_FILE_ONLY TRUE)
    foreach(prop IN ITEMS COMPILE_OPTIONS COMPILE_DEFINITIONS INCLUDE_DIRECTORIES)
        get_property(value SOURCE "${source}" PROPERTY ${prop})
        set_property(SOURCE "${output}" PROPERTY ${prop} "${value}")
    endforeach()
    set_property(SOURCE "${output}" APPEND PROPERTY INCLUDE_DIRECTORIES
        "${dir}" "${root}/port" "${CMAKE_CURRENT_LIST_DIR}")
    set_property(SOURCE "${output}" APPEND PROPERTY COMPILE_OPTIONS -mfma -frounding-math)
    set_property(SOURCE "${output}" APPEND PROPERTY COMPILE_DEFINITIONS SPU_RTZ_RESULT_GUARD=1)
    target_sources(${PORT_TARGET} PRIVATE "${output}")
endfunction()
tv_task()
