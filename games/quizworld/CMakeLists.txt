buzz_versions(quizworld versions)
foreach(version IN LISTS versions)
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
    buzz_register_game(GAME quizworld VERSION "${version}"
        SOURCE port EXECUTABLE BuzzQuizWorldRecomp
        OPTIONS ${options})
endforeach()
