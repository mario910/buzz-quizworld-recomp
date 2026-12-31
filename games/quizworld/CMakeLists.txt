foreach(version IN ITEMS eu100 us100 102-verified)
    set(options "-DBUZZ_NATIVE_GENERATION_DIR:PATH=@INPUT@"
        -DPORT_SPU_LS_DEBUG_HOOKS=OFF
        -C "${CMAKE_CURRENT_LIST_DIR}/DesktopOptions.cmake"
        "-DBUZZ_ONLINE_DEVELOPER=OFF" "-DBUZZ_RPCN=${BUZZ_RPCN}"
        "-DBUZZ_REVIVAL=${BUZZ_REVIVAL}"
        "-DBUZZ_ONLINE_CUSTOM_PACKS=${BUZZ_ONLINE_CUSTOM_PACKS}"
        "-DBUZZ_ONLINE_EXPERIMENTAL=${BUZZ_ONLINE_EXPERIMENTAL}")
    foreach(setting IN ITEMS PORT_PREPARATION_EXECUTABLE PORT_HLE_NID_TABLE
            BUZZ_EXPERIMENTAL_VULKAN BUZZ_USE_INSTALLED_VULKAN_DEPS FETCHCONTENT_SOURCE_DIR_IMGUI)
        if(DEFINED ${setting})
            list(APPEND options "-D${setting}=${${setting}}")
        endif()
    endforeach()
    if(version STREQUAL "us100")
        list(APPEND options -DPORT_NATIVE_JOB_PROFILE=us100-vulkan-native-v1)
    endif()
    if(version STREQUAL "102-verified" AND BUZZ_EXPERIMENTAL_VULKAN)
        list(APPEND options -DBUZZ_DEVELOPER_COMMON_DEFAULTS=ON)
    else()
        list(APPEND options -DBUZZ_DEVELOPER_COMMON_DEFAULTS=OFF)
    endif()
    buzz_register_game(GAME quizworld VERSION "${version}"
        SOURCE port EXECUTABLE BuzzQuizWorldRecomp
        OPTIONS ${options})
endforeach()
