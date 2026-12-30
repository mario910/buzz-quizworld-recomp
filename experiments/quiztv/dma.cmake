# Reuse the port's SDK adaptations in the same order as Quiz World.
option(QUIZTV_DMA "Enable the port's lock trim and guarded single/list DMA" ON)
option(BUZZ_SPU_JOB_RETURN "Use native SPURS completion where supported" ON)
if(BUZZ_SPU_JOB_RETURN)
    tv_runtime(runtime/spu/spu_channels.c)
    set_property(SOURCE "${CMAKE_BINARY_DIR}/quiztv_spu_channels.c" TARGET_DIRECTORY ps3recomp_runtime
        APPEND PROPERTY INCLUDE_DIRECTORIES "${root}/port")
endif()
if(QUIZTV_DMA)
    option(BUZZ_SPU_ATOMIC_LOCK_TRIM "Shorten DMA reservation critical sections" ON)
    option(BUZZ_SPU_LIST_PUT_LEAN "Use reservation-aware lean DMA" ON)
    include("${root}/cmake/BuzzSpuAtomicLock.cmake")
    include("${root}/cmake/BuzzSpuListPutLean.cmake")
endif()
