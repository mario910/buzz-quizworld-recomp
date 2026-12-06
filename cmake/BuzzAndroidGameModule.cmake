# Android split build (BUZZ_ANDROID_GAME_MODULE).
#
# libmain.so becomes the distributable shell: the ps3recomp runtime, renderer,
# input and UI. Every source BuzzPrepare generated from the user's game (the
# files under BUZZ_GAME_WORKSPACE) moves to the libbuzzgame target, which
# the device compiles itself and the shell dlopens (port/game_module.cpp). The
# HLE NID table is derived from the SDK, not the game, and stays in the shell.
#
# libbuzzgame is EXCLUDE_FROM_ALL: it exists so its exact compile commands land
# in compile_commands.json for the on-device build, and so a host build can
# produce a reference module (`ninja libbuzzgame`).
set(BUZZ_GAME_WORKSPACE "${BUZZ_NATIVE_GENERATION_DIR}" CACHE PATH "BuzzPrepare workspace whose generated sources form the game module")
if(NOT BUZZ_GAME_WORKSPACE)
    message(FATAL_ERROR "BUZZ_ANDROID_GAME_MODULE needs BUZZ_GAME_WORKSPACE (a BuzzPrepare workspace)")
endif()
get_filename_component(buzz_workspace "${BUZZ_GAME_WORKSPACE}" ABSOLUTE)

get_target_property(buzz_all_sources ${PROJECT_NAME} SOURCES)
set(buzz_shell_sources)
set(buzz_module_sources)
get_filename_component(buzz_hle_table "${HLE_NID_TABLE}" ABSOLUTE)
foreach(source IN LISTS buzz_all_sources)
    if(source MATCHES "^\\$<")
        list(APPEND buzz_shell_sources "${source}")
        continue()
    endif()
    get_filename_component(path "${source}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    string(FIND "${path}" "${buzz_workspace}/" prefix)
    if(prefix EQUAL 0 AND NOT path STREQUAL buzz_hle_table)
        list(APPEND buzz_module_sources "${path}")
    else()
        list(APPEND buzz_shell_sources "${source}")
    endif()
endforeach()
list(LENGTH buzz_module_sources buzz_module_count)
list(LENGTH buzz_shell_sources buzz_shell_count)
message(STATUS "Game module:     ${buzz_module_count} generated sources (shell keeps ${buzz_shell_count})")
if(buzz_module_count EQUAL 0)
    message(FATAL_ERROR "No generated sources found under ${buzz_workspace}")
endif()
set_property(TARGET ${PROJECT_NAME} PROPERTY SOURCES ${buzz_shell_sources})
target_sources(${PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/game_module.cpp")
target_compile_definitions(${PROJECT_NAME} PRIVATE BUZZ_ANDROID_GAME_MODULE=1)

# The two runtime readers of the lifted function table read the shell's copy,
# filled from the module when it loads.
set_property(SOURCE
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_loader.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/virtual_buzzer.cpp"
    TARGET_DIRECTORY ${PROJECT_NAME}
    APPEND PROPERTY COMPILE_DEFINITIONS
        function_table=buzz_shell_function_table
        function_table_count=buzz_shell_function_table_count)

# The module resolves ~1,400 runtime symbols from the shell: export the whole
# runtime, and join the global lookup group so header-defined weak globals have
# a single (shell) instance.
target_link_options(${PROJECT_NAME} PRIVATE
    "-Wl,-z,global"
    "-Wl,--whole-archive" "$<TARGET_FILE:ps3recomp_runtime>" "-Wl,--no-whole-archive")
set_property(TARGET ${PROJECT_NAME} APPEND PROPERTY LINK_DEPENDS "$<TARGET_FILE:ps3recomp_runtime>")

add_library(libbuzzgame SHARED EXCLUDE_FROM_ALL ${buzz_module_sources})
set_target_properties(libbuzzgame PROPERTIES OUTPUT_NAME buzzgame)
foreach(property CXX_STANDARD CXX_STANDARD_REQUIRED C_STANDARD C_STANDARD_REQUIRED)
    get_target_property(value ${PROJECT_NAME} ${property})
    if(value)
        set_property(TARGET libbuzzgame PROPERTY ${property} ${value})
    endif()
endforeach()
target_compile_definitions(libbuzzgame PRIVATE
    "$<TARGET_PROPERTY:${PROJECT_NAME},COMPILE_DEFINITIONS>")
target_include_directories(libbuzzgame PRIVATE
    "$<TARGET_PROPERTY:${PROJECT_NAME},INCLUDE_DIRECTORIES>")
target_compile_options(libbuzzgame PRIVATE
    "$<TARGET_PROPERTY:${PROJECT_NAME},COMPILE_OPTIONS>")
target_link_libraries(libbuzzgame PRIVATE ${PROJECT_NAME} log)
