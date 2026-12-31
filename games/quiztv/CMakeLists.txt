set(BUZZ_QUIZTV_100_DIR "" CACHE PATH "QuizTvProbe output for BCES00305")
option(QUIZTV_AVX2 "Enable reviewed AVX2/FMA kernels on supported CPUs" OFF)
option(QUIZTV_AUDIO "Use previously lifted MultiStream modules" OFF)
option(PS3RECOMP_RSX_VULKAN "Build the Vulkan backend for Quiz TV" OFF)
buzz_game(quiztv quiztv-100 BUZZ_QUIZTV_100_DIR probe.json ps3recomp/templates/project MyGameRecomp
    "-DRECOMP_DIR:PATH=${BUZZ_QUIZTV_100_DIR}/port/recompiled"
    "-DSPU_DIR:PATH=${BUZZ_QUIZTV_100_DIR}/port/spu"
    "-DPORT_EXTENSIONS=${CMAKE_SOURCE_DIR}/experiments/quiztv/port.cmake"
    "-DQUIZTV_AVX2=${QUIZTV_AVX2}" "-DQUIZTV_NATIVE=${QUIZTV_AVX2}"
    "-DQUIZTV_AUDIO=${QUIZTV_AUDIO}" "-DPS3RECOMP_RSX_VULKAN=${PS3RECOMP_RSX_VULKAN}"
    -DQUIZTV_NAMED_BINARY=ON)
