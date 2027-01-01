option(QUIZTV_AVX2 "Enable reviewed AVX2/FMA kernels on supported CPUs" OFF)
option(QUIZTV_AUDIO "Use previously lifted MultiStream modules" OFF)
option(PS3RECOMP_RSX_VULKAN "Build the Vulkan backend for Quiz TV" OFF)
set(desktop_options)
if(DEFINED FETCHCONTENT_SOURCE_DIR_IMGUI)
    list(APPEND desktop_options "-DFETCHCONTENT_SOURCE_DIR_IMGUI=${FETCHCONTENT_SOURCE_DIR_IMGUI}")
endif()
function(buzz_register_desktop game binary manifest)
    buzz_versions("${game}" versions)
    foreach(version IN LISTS versions)
      buzz_register_game(GAME "${game}" VERSION "${version}"
        SOURCE ps3recomp/templates/project EXECUTABLE MyGameRecomp
        OPTIONS -DQUIZTV_NAMED_BINARY=ON ${desktop_options}
        "-DBUZZ_GAME_ID=${game}" "-DBUZZ_BINARY=${binary}"
        "-DBUZZ_FAMILY=${game}-${version}" "-DBUZZ_MANIFEST=${manifest}"
        "-DCMAKE_PROJECT_MyGameRecomp_INCLUDE=${CMAKE_CURRENT_LIST_DIR}/prepare_hle.cmake"
        "-DRECOMP_DIR:PATH=@INPUT@/port/recompiled"
        "-DSPU_DIR:PATH=@INPUT@/port/spu"
        "-DPORT_EXTENSIONS=${CMAKE_CURRENT_LIST_DIR}/port.cmake"
        "-DQUIZTV_AVX2=${QUIZTV_AVX2}" "-DQUIZTV_NATIVE=${QUIZTV_AVX2}"
        "-DQUIZTV_AUDIO=${QUIZTV_AUDIO}" "-DPS3RECOMP_RSX_VULKAN=${PS3RECOMP_RSX_VULKAN}")
    endforeach()
endfunction()

file(READ "${profile_catalog}" catalog)
string(JSON count LENGTH "${catalog}" games)
math(EXPR last "${count}-1")
foreach(index RANGE 0 ${last})
    string(JSON binary ERROR_VARIABLE missing GET "${catalog}" games ${index} binary)
    if(NOT missing)
        string(JSON game GET "${catalog}" games ${index} game)
        string(JSON manifest GET "${catalog}" games ${index} manifest)
        buzz_register_desktop("${game}" "${binary}" "${manifest}")
    endif()
endforeach()
