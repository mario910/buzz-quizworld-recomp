# Loaded by the pinned SDK template through PORT_EXTENSIONS.
if(NOT BUZZ_GAME_ID)
    set(BUZZ_GAME_ID quiztv)
    set(BUZZ_FAMILY quiztv-100)
    set(BUZZ_BINARY BuzzQuizTVRecomp)
    set(BUZZ_MANIFEST probe.json)
endif()
if(QUIZTV_NAMED_BINARY)
    set_target_properties(${PORT_TARGET} PROPERTIES OUTPUT_NAME "${BUZZ_BINARY}")
endif()
option(QUIZTV_AVX2 "Compile lifted SPU code for an AVX2-capable host" OFF)
if(QUIZTV_AVX2)
    if(NOT CMAKE_C_COMPILER_ID MATCHES "Clang" OR NOT SPU_LIFTED)
        message(FATAL_ERROR "The AVX2 experiment requires Clang and generated SPU sources")
    endif()
    set_property(SOURCE ${SPU_LIFTED} APPEND PROPERTY COMPILE_OPTIONS -mavx2 -ffp-contract=off)
endif()
set(root "${CMAKE_CURRENT_LIST_DIR}/../..")
find_program(PORT_PREPARATION_EXECUTABLE NAMES BuzzPrepare REQUIRED)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PORT_PREPARATION_EXECUTABLE}" "${SPU_DIR}/../../${BUZZ_MANIFEST}")
execute_process(COMMAND "${PORT_PREPARATION_EXECUTABLE}" --catalog describe "${BUZZ_FAMILY}" "${SPU_DIR}/../.."
    OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
set(ZLIB_BUILD_TESTING OFF)
set(ZLIB_BUILD_SHARED OFF)
set(ZLIB_INSTALL OFF)
add_subdirectory("${root}/third_party/zlib" "${CMAKE_BINARY_DIR}/zlib" EXCLUDE_FROM_ALL)
set(media_dir "${CMAKE_CURRENT_LIST_DIR}")
if(NOT BUZZ_GAME_ID STREQUAL "quiztv")
    set(media_dir "${SPU_DIR}/../../analysis/media")
    set(QUIZTV_NATIVE OFF)
    set(QUIZTV_PACKETS OFF)
    set(QUIZTV_AUDIO OFF)
endif()
set(media_adapters "${media_dir}/edge_decompress.cpp" "${media_dir}/video_queue.cpp")
target_sources(${PORT_TARGET} PRIVATE ${media_adapters})
set_source_files_properties(${media_adapters} PROPERTIES INCLUDE_DIRECTORIES
    "${root}/port;${root}/third_party/zlib;${CMAKE_BINARY_DIR}/zlib")
target_sources(${PORT_TARGET} PRIVATE "${CMAKE_CURRENT_LIST_DIR}/hooks.cpp")
target_link_libraries(${PORT_TARGET} PRIVATE $<LINK_ONLY:zlibstatic>)
include("${root}/cmake/BuzzDesktop.cmake")
set(BUZZ_EXPERIMENTAL_VULKAN ${PS3RECOMP_RSX_VULKAN})
if(APPLE)
    enable_language(OBJCXX)
elseif(UNIX)
    find_package(SDL2 REQUIRED)
    target_link_libraries(${PORT_TARGET} PRIVATE SDL2::SDL2)
endif()
target_sources(${PORT_TARGET} PRIVATE ${buzz_desktop_sources})
buzz_desktop_link(${PORT_TARGET})
set_property(SOURCE ${buzz_desktop_sources} APPEND PROPERTY COMPILE_DEFINITIONS BUZZ_QUIZTV_DESKTOP=1)
if(MSVC)
    set_property(SOURCE ${buzz_desktop_sources} APPEND PROPERTY COMPILE_OPTIONS /utf-8)
endif()
if(BUZZ_EXPERIMENTAL_VULKAN)
    set_property(SOURCE ${buzz_desktop_sources} APPEND PROPERTY COMPILE_DEFINITIONS BUZZ_EXPERIMENTAL_VULKAN=1)
endif()
option(QUIZTV_AUDIO "Use fingerprint-checked MultiStream lifts" OFF)
if(QUIZTV_AUDIO)
    set(audio "${SPU_DIR}/../../analysis/audio")
    set(modules "${audio}/atrac/spu_recomp.c" "${audio}/compressor/spu_recomp.c"
        "${audio}/vumeter/spu_recomp.c")
    target_sources(${PORT_TARGET} PRIVATE ${modules} "${audio}/mstream_register.c")
    set_source_files_properties(${modules} PROPERTIES COMPILE_DEFINITIONS SPU_USE_DISPATCH_MT
        COMPILE_OPTIONS "-O2;-ffp-contract=off")
    if(QUIZTV_AVX2)
        set_property(SOURCE ${modules} APPEND PROPERTY COMPILE_OPTIONS -mavx2)
    endif()
endif()

# EDGE uses an absolute load from the resident SPURS kernel to select the
# output ring. Raw jobs run at LS zero, where 0x1C8 contains instructions.
# Supply only the lane word at these two verified reads. Mirroring the whole
# kernel also changes chain scheduling and stalls this game's startup.
option(QUIZTV_NATIVE "Use Quiz World x64 RTZ kernels in verified Quiz TV jobs" ${QUIZTV_AVX2})
set(tv_jobs 34 39)
set(brain_fp OFF)
if(QUIZTV_AVX2 AND BUZZ_FAMILY MATCHES "^(brainuk|lamiglowki)-100$")
    set(brain_fp ON)
    list(APPEND tv_jobs 32 33 35 36 37 40)
    target_sources(${PORT_TARGET} PRIVATE "${CMAKE_CURRENT_LIST_DIR}/native.c")
    set(job_flags --brain)
    set(indices "${CMAKE_CURRENT_LIST_DIR}/indices.cpp")
    target_sources(${PORT_TARGET} PRIVATE "${indices}")
    set_source_files_properties("${indices}" PROPERTIES INCLUDE_DIRECTORIES
        "${root}/port;${root}/ps3recomp/runtime/spu" COMPILE_OPTIONS "-mavx2;-mfma"
        COMPILE_DEFINITIONS BUZZ_BRAIN_EDGE=1)
endif()
set(music_fp OFF)
if(BUZZ_GAME_ID STREQUAL "musicquiz")
    set(tv_jobs "")
    if(QUIZTV_AVX2 AND BUZZ_FAMILY STREQUAL "musicquiz-100")
        set(music_fp ON)
        # Job 36 must retain the SDK dispatch and FP environment. The
        # fused version faults during the transition to the first menu.
        set(tv_jobs 32 34 35 37 41 42 44)
        set(job_flags --music)
        target_sources(${PORT_TARGET} PRIVATE "${CMAKE_CURRENT_LIST_DIR}/native.c")
        set_property(SOURCE "${CMAKE_CURRENT_LIST_DIR}/native.c" APPEND PROPERTY COMPILE_DEFINITIONS BUZZ_MUSIC_FP=1)
    endif()
endif()
if(QUIZTV_NATIVE)
    if(NOT QUIZTV_AVX2)
        message(FATAL_ERROR "Quiz TV native jobs require the AVX2/FMA build")
    endif()
    option(QUIZTV_JOBS "Fuse Quiz TV job branches and use EDGE host kernels" ON)
    set(job_flags)
    if(QUIZTV_JOBS)
        set(job_flags --jobs)
        set(indices "${CMAKE_CURRENT_LIST_DIR}/indices.cpp")
        target_sources(${PORT_TARGET} PRIVATE "${indices}")
        set_source_files_properties("${indices}" PROPERTIES INCLUDE_DIRECTORIES
            "${root}/port;${root}/ps3recomp/runtime/spu" COMPILE_OPTIONS "-mavx2;-mfma")
    endif()
    list(APPEND tv_jobs 32 33 35 36 37 40)
    target_sources(${PORT_TARGET} PRIVATE "${CMAKE_CURRENT_LIST_DIR}/native.c")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/spurs.cmake")
if(QUIZTV_NATIVE OR brain_fp)
    include("${CMAKE_CURRENT_LIST_DIR}/video.cmake")
endif()
if(QUIZTV_NATIVE)
    include("${CMAKE_CURRENT_LIST_DIR}/task.cmake")
endif()
if(QUIZTV_NATIVE OR brain_fp OR BUZZ_FAMILY STREQUAL "musicquiz-100")
    include("${CMAKE_CURRENT_LIST_DIR}/dma.cmake")
endif()
foreach(job IN LISTS tv_jobs)
    set(dir "${SPU_DIR}/tv_job_${job}")
    set(source "${dir}/spu_recomp.c")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" body)
    if(NOT music_fp AND (job EQUAL 34 OR job EQUAL 39))
        set(read_lane "ctx->gpr[3] = spu_ls_read128(ctx, 0x1C0);")
        set(rotate "ctx->gpr[3] = spu_rotqbyi(ctx->gpr[3], 8);
        SPU_RET(ctx);")
        tv_replace("${read_lane}
        ${rotate}" "${read_lane}
        extern uint32_t spurs_job_get_spu_num(void);
        ctx->gpr[3]._u32[2] = spurs_job_get_spu_num();
        ${rotate}")
    endif()
    if(QUIZTV_NATIVE OR brain_fp OR music_fp)
        if(body MATCHES "spu_(df|fesd|frds|fscr)" OR
           (NOT job EQUAL 36 AND NOT body MATCHES "spu_fma[(]"))
            message(FATAL_ERROR "Recheck the single-precision contract for job ${job}")
        endif()
        tv_replace("#include \"spu_helpers.h\"" "#include \"spu_helpers.h\"
extern int tv_fp_${job};
#define BUZZ_NATIVE_FP_MODE tv_fp_${job}
#define BUZZ_NATIVE_FP_LABEL \"quiztv-fp-${job}\"
#include \"native_image40_fp.h\"")
    endif()
    set(output "${CMAKE_BINARY_DIR}/quiztv_edge_${job}.c")
    file(CONFIGURE OUTPUT "${output}" CONTENT "${body}" @ONLY)
    if(QUIZTV_NATIVE OR brain_fp OR music_fp)
        set(opt "${CMAKE_BINARY_DIR}/quiztv_compute_${job}.c")
        execute_process(COMMAND "${PORT_PREPARATION_EXECUTABLE}" --quiztv-codegen lower "${output}" "${opt}" "${job}" ${job_flags}
            COMMAND_ERROR_IS_FATAL ANY)
        set(output "${opt}")
    endif()
    set_source_files_properties("${source}" PROPERTIES HEADER_FILE_ONLY TRUE)
    target_sources(${PORT_TARGET} PRIVATE "${output}")
    foreach(prop IN ITEMS COMPILE_OPTIONS COMPILE_DEFINITIONS INCLUDE_DIRECTORIES)
        get_property(value SOURCE "${source}" PROPERTY ${prop})
        set_property(SOURCE "${output}" PROPERTY ${prop} "${value}")
    endforeach()
    set_property(SOURCE "${output}" APPEND PROPERTY INCLUDE_DIRECTORIES "${dir}")
    if(QUIZTV_NATIVE OR brain_fp OR music_fp)
        set_property(SOURCE "${output}" APPEND PROPERTY INCLUDE_DIRECTORIES "${root}/port" "${CMAKE_CURRENT_LIST_DIR}")
        set_property(SOURCE "${output}" APPEND PROPERTY COMPILE_OPTIONS -mfma -frounding-math)
        set_property(SOURCE "${output}" APPEND PROPERTY COMPILE_DEFINITIONS
            SPU_LS_DEBUG_HOOKS=0 SPU_RTZ_RESULT_GUARD=1 SPU_WRCH_FASTPATH=1 SPU_DIRECT_HOPS=1)
    endif()
endforeach()
if(WIN32 AND PS3RECOMP_RSX_VULKAN)
    set(entry "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${entry}")
    file(READ "${entry}" body)
    if(QUIZTV_STANDALONE)
        if(NOT BUZZ_GAME_ID STREQUAL "quiztv")
            set_property(SOURCE "${CMAKE_BINARY_DIR}/quiztv_main.cpp" APPEND PROPERTY
                COMPILE_DEFINITIONS BUZZ_LIFTED_ONLY=1 "BUZZ_WINDOW_NAME=\"${BUZZ_BINARY}\"")
            if(BUZZ_FAMILY STREQUAL "musicquiz-100")
                set_property(SOURCE "${CMAKE_BINARY_DIR}/quiztv_main.cpp" APPEND PROPERTY
                    COMPILE_DEFINITIONS BUZZ_MUSIC_SPURS=1)
                if(music_fp AND QUIZTV_DMA AND BUZZ_SPU_LIST_PUT_LEAN AND QUIZTV_ORDERED_PUT)
                    set_property(SOURCE "${CMAKE_BINARY_DIR}/quiztv_main.cpp" APPEND PROPERTY
                        COMPILE_DEFINITIONS BUZZ_MUSIC_FP=1)
                endif()
            elseif(brain_fp)
                set_property(SOURCE "${CMAKE_BINARY_DIR}/quiztv_main.cpp" APPEND PROPERTY
                    COMPILE_DEFINITIONS BUZZ_BRAIN_FP=1)
                if(QUIZTV_DMA AND BUZZ_SPU_LIST_PUT_LEAN AND QUIZTV_ORDERED_PUT)
                    set_property(SOURCE "${CMAKE_BINARY_DIR}/quiztv_main.cpp" APPEND PROPERTY
                        COMPILE_DEFINITIONS BUZZ_ORDERED_EDGE=1)
                endif()
            endif()
        endif()
        tv_replace("int main(int argc, char** argv)\n{" [=[#include "standalone.h"
int main(int argc, char** argv)
{
    if (argc == 2 && !strcmp(argv[1], "--runtime-defaults"))
        return quiz_tv_defaults(true);
    char executable[] = "EBOOT.elf";
    char* local_args[] = {argv[0], executable, nullptr};
    if (argc == 1) {
        if (!quiz_tv_runtime()) return 2;
        argc = 2;
        argv = local_args;
    }]=])
    endif()
    tv_replace("#if defined(_WIN32)\nextern \"C\" int  rsx_d3d12_backend_init"
               "#if defined(_WIN32) && !defined(PS3RECOMP_RSX_VULKAN)\nextern \"C\" int  rsx_d3d12_backend_init")
    tv_replace("    timeBeginPeriod(1);" [=[#ifdef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
    // Keep the runner's existing 1 ms request active when Windows occludes
    // a background test window. Leave process execution speed unchanged.
    const char* backgroundTimer = getenv("RSX_WINDOW_BACKGROUND");
    if (backgroundTimer && !strcmp(backgroundTimer, "1")) {
        PROCESS_POWER_THROTTLING_STATE state = {};
        state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        state.ControlMask = PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
        if (SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state)))
            fprintf(stderr, "[quiztv-sync] background timer request enabled\n");
    }
#endif
    timeBeginPeriod(1);]=])
    include("${CMAKE_CURRENT_LIST_DIR}/packets.cmake")
    include("${CMAKE_CURRENT_LIST_DIR}/fifo.cmake")
    include("${CMAKE_CURRENT_LIST_DIR}/clock.cmake")
    set(output "${CMAKE_BINARY_DIR}/quiztv_main.cpp")
    file(CONFIGURE OUTPUT "${output}" CONTENT "${body}" @ONLY)
    set_source_files_properties("${entry}" PROPERTIES HEADER_FILE_ONLY TRUE)
    set_source_files_properties("${output}" PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR};${CMAKE_CURRENT_LIST_DIR}")
    target_sources(${PORT_TARGET} PRIVATE "${output}")
endif()
