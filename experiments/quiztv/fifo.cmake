# Compose the same SDK overlays as the Quiz World port. Only the generated
# consumer and producer files need the port headers in this SDK template.
option(QUIZTV_FIFO "Use the Quiz World FIFO and renderer paths" ON)
if(QUIZTV_FIFO)
    set(BUZZ_RENDERER_CPU_REFINEMENTS ON)
    set(BUZZ_RENDERER_VERTEX_FETCH ON)
    set(BUZZ_RENDERER_TEXTURE_SNAPSHOT ON)
    set(BUZZ_RENDERER_DIRECT_DRAW ON)
    set(BUZZ_RENDERER_INDEX_FUSION ON)
    set(BUZZ_RENDERER_PACKED_FUSION ON)
    set(BUZZ_RENDERER_VERTEX_STREAM ON)
    set(BUZZ_RENDERER_CONSTANT_RANGES ON)
    set(BUZZ_RENDERER_PIPELINE_LOOKUP ON)
    set(BUZZ_RENDERER_INDEX_PREPARE ON)
    set(BUZZ_RENDERER_STATE_PACKETS ON)
    set(BUZZ_RSX_READY_CHECK ON)
    set(BUZZ_RSX_PARK_WAKE ON)
    set(BUZZ_RSX_METHOD_FASTPATH ON)
    include("${root}/cmake/BuzzRendererCpu.cmake")
    if(QUIZTV_AVX2)
        buzz_renderer_replace("    /* Four independent FNV lanes over 32-byte blocks:"
[=[    if (span >= 1024) {
        static int wide = -1;
        if (wide < 0) {
            const char *opt = getenv("QUIZTV_TEXTURE_KEY");
            wide = opt && *opt && strcmp(opt, "0") != 0;
            fprintf(stderr, "[quiztv] wide texture key=%d\n", wide);
        }
        if (wide) {
            *readable = 1;
            return tv_texture_key(src, span);
        }
    }
    /* Four independent FNV lanes over 32-byte blocks:]=])
        file(CONFIGURE OUTPUT "${patched_engine}" CONTENT
            "#include \"texture_key.h\"\n${renderer_prefix}\n${engine_text}" @ONLY)
        set_property(SOURCE "${patched_engine}" TARGET_DIRECTORY ps3recomp_runtime
            APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_CURRENT_LIST_DIR}")
    endif()
    include("${root}/cmake/BuzzRendererStatePackets.cmake")
    include("${root}/cmake/BuzzFifoReady.cmake")
    include("${root}/cmake/BuzzFifoParkWake.cmake")
    include("${root}/cmake/BuzzFifoMethods.cmake")
    set_property(SOURCE "${patched_engine}" "${method_output}" TARGET_DIRECTORY ps3recomp_runtime
        APPEND PROPERTY INCLUDE_DIRECTORIES "${root}/port")
    set_property(SOURCE "${CMAKE_BINARY_DIR}/quiztv_main.cpp" "${CMAKE_CURRENT_LIST_DIR}/hooks.cpp"
        APPEND PROPERTY
        COMPILE_DEFINITIONS QUIZTV_FIFO=1)
endif()
tv_runtime(runtime/syscalls/sys_timer.c)
include("${CMAKE_CURRENT_LIST_DIR}/trace.cmake")
