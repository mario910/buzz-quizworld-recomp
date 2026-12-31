# Shared host services. The game owns guest bindings and initialization order.
set(buzz_desktop_sources
    virtual_buzzer.cpp buzzer_input_config.cpp buzzer_input_win32.cpp
    buzzer_hid_win32.cpp pc_settings.cpp pc_runtime.cpp
    frame_limit.cpp pc_settings_file.cpp pc_overlay.cpp pc_texture_upscaler.cpp
    ../third_party/qrcodegen/qrcodegen.cpp)
list(TRANSFORM buzz_desktop_sources PREPEND "${CMAKE_CURRENT_LIST_DIR}/../port/")

function(buzz_desktop_link target)
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/BuzzPhone.cmake")
    target_link_libraries(${target} PRIVATE buzz_phone)
    if(WIN32 OR APPLE OR BUZZ_EXPERIMENTAL_VULKAN)
        include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/BuzzImGui.cmake")
        target_link_libraries(${target} PRIVATE buzz_game_imgui)
    endif()
    if(WIN32)
        target_sources(${target} PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../port/buzzer_winusb.cpp")
        target_link_libraries(${target} PRIVATE user32 hid winusb cfgmgr32 advapi32 ole32 gdi32 winmm)
    elseif(APPLE)
        find_package(SDL2 REQUIRED)
        target_sources(${target} PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../port/macos_input.mm")
        target_link_libraries(${target} PRIVATE SDL2::SDL2)
    endif()
endfunction()
