# Only an explicitly requested developer build opts in. Release/Debug,
# CI and an inherited process environment are never feature switches.
include_guard(GLOBAL)
include(CMakeDependentOption)
option(BUZZ_ONLINE_DEVELOPER "Enable desktop online feature defaults" OFF)
option(BUZZ_RPCN "RPCN accounts and friends in BuzzSetup" ${BUZZ_ONLINE_DEVELOPER})
cmake_dependent_option(BUZZ_REVIVAL "Enable the configured Buzz service in game"
    ${BUZZ_ONLINE_DEVELOPER} "BUZZ_RPCN" OFF)
cmake_dependent_option(BUZZ_ONLINE_CUSTOM_PACKS "Negotiate compatible Studio packs"
    ${BUZZ_ONLINE_DEVELOPER} "BUZZ_REVIVAL" OFF)
cmake_dependent_option(BUZZ_ONLINE_EXPERIMENTAL "Enable seeded sofa game plans"
    ${BUZZ_ONLINE_DEVELOPER} "BUZZ_REVIVAL" OFF)
if(ANDROID OR BUZZ_PREPARE_CLI_ONLY)
    set(BUZZ_RPCN OFF)
    set(BUZZ_REVIVAL OFF)
    set(BUZZ_ONLINE_CUSTOM_PACKS OFF)
    set(BUZZ_ONLINE_EXPERIMENTAL OFF)
endif()

function(buzz_online_features target)
    foreach(flag BUZZ_RPCN BUZZ_REVIVAL BUZZ_ONLINE_CUSTOM_PACKS BUZZ_ONLINE_EXPERIMENTAL)
        if(${flag})
            target_compile_definitions(${target} PRIVATE ${flag}=1)
        endif()
    endforeach()
endfunction()
