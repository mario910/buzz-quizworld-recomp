cmake_minimum_required(VERSION 3.31)
# Older Ninja generators can quote DEP_FILE as a literal filename for external
# sources under paths containing parentheses/spaces, silently losing header
# dependencies (Kitware/CMake #26287).
#
# Synthetic unit tests of the PC port's host code (settings, controllers, phone
# buzzers, host overlay/controls, game paths). They need no game files,
# generated code, controllers or desktop input, and build in CI on Windows,
# Linux and macOS.
project(BuzzPortTests LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# The SDK's C sources use C11 atomics (MSVC needs them enabled explicitly).
set(CMAKE_C_STANDARD 11)
if(MSVC AND NOT CMAKE_C_COMPILER_ID STREQUAL "Clang")
    add_compile_options($<$<COMPILE_LANGUAGE:C>:/experimental:c11atomics>)
endif()
enable_testing()
include(../cmake/BuzzOnline.cmake)

set(root "${CMAKE_CURRENT_SOURCE_DIR}/..")
include("${root}/cmake/BuzzPhone.cmake")

# The PC settings/controller sources shared by several tests.
add_library(buzz_port_settings STATIC
    ${root}/port/buzzer_input_config.cpp ${root}/port/pc_settings.cpp ${root}/port/pc_settings_file.cpp)
target_include_directories(buzz_port_settings PUBLIC ${root}/port)

function(buzz_test name)
    cmake_parse_arguments(T "" "" "SOURCES;LIBRARIES;INCLUDES" ${ARGN})
    string(REPLACE "-" "_" target "${name}_test")
    add_executable(${target} ${T_SOURCES})
    buzz_online_features(${target})
    target_link_libraries(${target} PRIVATE ${T_LIBRARIES})
    target_include_directories(${target} PRIVATE ${T_INCLUDES})
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
    add_test(NAME ${name} COMMAND ${target})
endfunction()

if(EXISTS "${root}/ps3recomp/include/ps3emu/host_controls.h" AND EXISTS "${root}/mods/classic-rounds/rounds.adpcm")
    buzz_test(round-voice SOURCES round-voice-test.cpp INCLUDES "${root}/ps3recomp/include")
    target_compile_definitions(round_voice_test PRIVATE CLASSIC_PATH="${root}/mods/classic-rounds")
endif()

find_path(BUZZ_VULKAN_HEADERS vulkan/vulkan_core.h
    HINTS "${root}/build-vulkan-windows/_deps/ps3_vk_headers-src/include")
if(BUZZ_VULKAN_HEADERS AND (NOT MSVC OR CMAKE_C_COMPILER_ID STREQUAL "Clang"))
    buzz_test(vulkan-pipeline-cache SOURCES vulkan-pipeline-cache-test.c INCLUDES "${BUZZ_VULKAN_HEADERS}")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        buzz_test(vulkan-startup-trace SOURCES vulkan-startup-trace-test.c INCLUDES "${BUZZ_VULKAN_HEADERS}")
    endif()
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/pipeline-fixture")
    set_tests_properties(vulkan-pipeline-cache PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/pipeline-fixture"
        ENVIRONMENT "BUZZ_VK_PIPELINE_CACHE=1")
endif()

buzz_test(phone-sessions SOURCES phone-sessions-test.cpp ${root}/port/phone_sessions.cpp)
buzz_test(phone-server SOURCES phone-server-test.cpp LIBRARIES buzz_phone)
set_tests_properties(phone-server PROPERTIES TIMEOUT 30)
find_program(BUZZ_NODE_EXECUTABLE node)
if(BUZZ_NODE_EXECUTABLE)
    add_test(NAME phone-reconnect COMMAND "${BUZZ_NODE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/phone-reconnect-test.mjs")
endif()
buzz_test(buzzer-input SOURCES buzzer-input-test.cpp LIBRARIES buzz_port_settings)
if(MSVC)
    target_compile_options(buzzer_input_test PRIVATE /UNDEBUG)
else()
    target_compile_options(buzzer_input_test PRIVATE -UNDEBUG)
endif()
buzz_test(buzzer-hid SOURCES buzzer-hid-test.cpp)
find_package(Threads REQUIRED)
if(EXISTS "${root}/third_party/zlib/CMakeLists.txt")
    set(ZLIB_BUILD_TESTING OFF)
    set(ZLIB_BUILD_SHARED OFF)
    set(ZLIB_INSTALL OFF)
    add_subdirectory("${root}/third_party/zlib" zlib EXCLUDE_FROM_ALL)
endif()
buzz_test(update-defaults SOURCES update-defaults-test.cpp "${root}/port/runtime_defaults.cpp")
target_compile_definitions(update_defaults_test PRIVATE BUZZ_COMMON_DEFAULTS_ONLY=1 BUZZ_UPDATE_COMPLETION=1)
set_tests_properties(update-defaults PROPERTIES ENVIRONMENT_MODIFICATION
    "PS3RECOMP_VK_PRESENT_MODE=unset:;SPURS_JTS_WAKE=unset:;SPURS_POOL_SEQUENCE=set:0;BUZZ_NATIVE_COMPLETION=unset:;BUZZ_GEOMETRY_JOB=unset:")
buzz_test(game-adapter SOURCES game-adapter-test.cpp
    INCLUDES "${root}/port" "${CMAKE_CURRENT_SOURCE_DIR}/media-fixture")
foreach(game IN ITEMS quizworld quiztv)
    if(game STREQUAL "quiztv" AND NOT EXISTS "${root}/games/quiztv/video_queue.cpp")
        continue()
    endif()
    buzz_test(video-queue-${game} SOURCES video-queue-hle-test.cpp
        INCLUDES "${root}/port" "${CMAKE_CURRENT_SOURCE_DIR}/media-fixture"
        LIBRARIES Threads::Threads)
    if(game STREQUAL "quiztv")
        target_compile_definitions(video_queue_quiztv_test PRIVATE TEST_QUIZTV)
    endif()
    if(TARGET zlibstatic)
        buzz_test(edge-inflate-${game} SOURCES edge-inflate-test.cpp
            INCLUDES "${root}/port" "${CMAKE_CURRENT_SOURCE_DIR}/media-fixture"
            LIBRARIES zlibstatic)
        if(game STREQUAL "quiztv")
            target_compile_definitions(edge_inflate_quiztv_test PRIVATE TEST_QUIZTV)
        endif()
    endif()
endforeach()
if(NOT MSVC OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
    buzz_test(vulkan-compile-draws SOURCES vulkan-compile-draws-test.c)
endif()
buzz_test(vulkan-compile-pool SOURCES vulkan-compile-pool-test.cpp LIBRARIES Threads::Threads)
set_tests_properties(vulkan-compile-pool PROPERTIES TIMEOUT 20)
buzz_test(vulkan-shader-writer SOURCES vulkan-shader-writer-test.cpp LIBRARIES Threads::Threads)
buzz_test(buzzer-hid-sdl SOURCES buzzer-hid-sdl-test.cpp LIBRARIES Threads::Threads)
option(BUZZ_TEST_SDL_VIRTUAL "Exercise the SDL2 input adapter and virtual receivers" OFF)
if(BUZZ_TEST_SDL_VIRTUAL AND NOT WIN32 AND NOT ANDROID)
    find_package(SDL2 2.24 CONFIG REQUIRED)
    buzz_test(buzzer-sdl-virtual SOURCES buzzer-sdl-virtual-test.cpp
              ${root}/port/buzzer_input_win32.cpp LIBRARIES buzz_port_settings SDL2::SDL2)
endif()
if(WIN32 OR TARGET buzzer_sdl_virtual_test)
    add_executable(buzzer_local_multiplayer_test buzzer-local-multiplayer-test.cpp ${root}/port/phone_sessions.cpp)
    target_link_libraries(buzzer_local_multiplayer_test PRIVATE buzz_port_settings)
    if(NOT WIN32)
        target_link_libraries(buzzer_local_multiplayer_test PRIVATE SDL2::SDL2)
    endif()
    foreach(players IN ITEMS 4 8)
        foreach(scenario IN ITEMS gameplay joining full-bank sessions early-handset early-p1 keyboard-menu)
            add_test(NAME buzzer-local-${players}-${scenario} COMMAND buzzer_local_multiplayer_test ${players} ${scenario})
        endforeach()
    endforeach()
    add_test(NAME buzzer-local-8-late-bank COMMAND buzzer_local_multiplayer_test 8 late-bank)
    add_test(NAME buzzer-local-8-early-bank COMMAND buzzer_local_multiplayer_test 8 early-bank)
    add_test(NAME buzzer-local-4-abandoned-handsets COMMAND buzzer_local_multiplayer_test 4 abandoned-handsets)
endif()
buzz_test(buzzer-protocol SOURCES buzzer-protocol-test.cpp)
buzz_test(sony-pad SOURCES sony-pad-test.cpp ${root}/port/buzzer_input_config.cpp)
buzz_test(answer-hints SOURCES answer-hints-test.cpp)
if(BUZZ_REVIVAL)
    buzz_test(rpcn-lobby SOURCES rpcn-lobby-test.cpp)
    target_compile_features(rpcn_lobby_test PRIVATE cxx_std_20)
endif()
buzz_test(online-config SOURCES online-config-test.cpp)
buzz_test(pc-settings SOURCES pc-settings-test.cpp LIBRARIES buzz_port_settings)
buzz_test(bc-decode SOURCES bc-decode-test.c)
if(WIN32)
    buzz_test(buzzer-hid-win32 SOURCES buzzer-hid-win32-test.cpp)
    buzz_test(buzzer-winusb SOURCES buzzer-winusb-test.cpp LIBRARIES cfgmgr32 advapi32 ole32)
    buzz_test(buzzer-host-menu SOURCES buzzer-host-menu-test.cpp LIBRARIES buzz_port_settings)
    add_test(NAME buzzer-pad-menu-tap COMMAND buzzer_host_menu_test tap)
    add_test(NAME buzzer-pad-menu-hold COMMAND buzzer_host_menu_test hold)
endif()

# Tests of the PS3Recomp SDK host layer need the ps3recomp submodule.
if(EXISTS "${root}/ps3recomp/libs/system/host_controls.c")
    if(UNIX)
        buzz_test(spurs-job-pool SOURCES spurs-job-pool-test.c
                  ${root}/ps3recomp/runtime/spu/spurs_job_pool.c
                  ${root}/ps3recomp/runtime/platform/win32_compat.c
                  INCLUDES ${root}/ps3recomp/include ${root}/ps3recomp/runtime
                  LIBRARIES Threads::Threads)
        # The test submits jobs inside assert(), including in Release CI.
        target_compile_options(spurs_job_pool_test PRIVATE -UNDEBUG)
        add_test(NAME spurs-job-pool-caller COMMAND spurs_job_pool_test)
        set_tests_properties(spurs-job-pool PROPERTIES
            ENVIRONMENT "SPURS_POOL_SPIN_US=0;SPURS_POOL_CALLER_HELP=0;SPURS_POOL_HELPERS=0")
        set_tests_properties(spurs-job-pool-caller PROPERTIES
            ENVIRONMENT "SPURS_POOL_SPIN_US=0;SPURS_POOL_CALLER_HELP=1;SPURS_POOL_HELPERS=0")
    endif()
    if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
        include("${root}/port/trophy_ids.cmake")
        buzz_test(trophy-bridge SOURCES trophy-bridge-test.cpp ${root}/port/trophy_bridge.cpp
            INCLUDES "${CMAKE_CURRENT_BINARY_DIR}" ${root}/port ${root}/ps3recomp/include
                ${root}/ps3recomp/runtime/ppu ${root}/ps3recomp/libs/network
                ${root}/ps3recomp/libs/system)
        add_test(NAME trophy-bridge-standalone COMMAND trophy_bridge_test standalone)
        set_tests_properties(trophy-bridge trophy-bridge-standalone PROPERTIES TIMEOUT 10)
    endif()
    buzz_test(game-host-paths SOURCES game-host-paths-test.cpp ${root}/ps3recomp/libs/system/cellGame.c
              INCLUDES ${root}/ps3recomp/include ${root}/ps3recomp/libs/system)
    add_library(buzz_host_controls STATIC ${root}/ps3recomp/libs/system/host_controls.c)
    target_include_directories(buzz_host_controls PUBLIC ${root}/ps3recomp/include)
    buzz_test(host-controls SOURCES host-controls-test.cpp LIBRARIES buzz_host_controls)
    buzz_test(host-overlay SOURCES host-overlay-test.cpp ${root}/ps3recomp/libs/system/host_overlay.c
              INCLUDES ${root}/ps3recomp/include)
    add_library(buzz_pc_runtime STATIC ${root}/port/pc_runtime.cpp ${root}/port/pc_texture_upscaler.cpp)
    target_link_libraries(buzz_pc_runtime PUBLIC buzz_port_settings buzz_host_controls buzz_phone)
    buzz_test(pc-runtime SOURCES pc-runtime-test.cpp LIBRARIES buzz_pc_runtime)
    buzz_test(quiztv-runtime SOURCES pc-runtime-test.cpp
        ${root}/port/pc_runtime.cpp ${root}/port/pc_texture_upscaler.cpp
        LIBRARIES buzz_port_settings buzz_host_controls buzz_phone)
    target_compile_definitions(quiztv_runtime_test PRIVATE BUZZ_QUIZTV_DESKTOP=1)
endif()
