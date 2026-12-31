foreach(version IN ITEMS eu100 us100 102-verified)
    string(TOUPPER "${version}" suffix)
    string(REPLACE "-" "_" suffix "${suffix}")
    set(key "BUZZ_QUIZWORLD_${suffix}_DIR")
    set(${key} "" CACHE PATH "BuzzPrepare output for quizworld-${version}")
    if(NOT ${key})
        continue()
    endif()
    set(options "-DBUZZ_NATIVE_GENERATION_DIR:PATH=${${key}}"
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
    buzz_game(quizworld quizworld-${version} ${key} analysis/game-generation.json
        port BuzzQuizWorldRecomp ${options})
endforeach()
