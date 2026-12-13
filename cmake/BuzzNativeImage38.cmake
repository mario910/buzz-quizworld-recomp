# Native image 38 (port/native_image38.cpp): the serial chain's small gather
# jobs, fully on the answer-reveal critical path. The lifted entry is renamed
# in its own translation unit and kept as the fallback; the native file takes
# over the registered entry symbol. Pinned to the lifted program it mirrors.
# Runtime switch: BUZZ_IMAGE38=0.
option(BUZZ_IMAGE38_NATIVE "Native image 38 gather job" ON)
if(NOT BUZZ_IMAGE38_NATIVE OR NOT SPU_LIFTED)
    return()
endif()
set(buzz_image38_source "${SPU_DIR}/buzz_job_39d9/spu_recomp.c")
list(FIND SPU_LIFTED "${buzz_image38_source}" buzz_image38_index)
if(buzz_image38_index LESS 0)
    message(STATUS "Native image 38: lifted buzz_job_39d9 not in this build")
    return()
endif()
file(SHA256 "${buzz_image38_source}" buzz_image38_sha)
# The native preparation and Python lifters emit the same update program
# with different generator comments on the first line.
if(buzz_image38_sha STREQUAL "42e5d830156b491397d29535c1a9d13c9a31a12abeeb1bbdbb99ee63b9781adb" OR
   buzz_image38_sha STREQUAL "814be6e374292607597f6ba05161816fe8594f8ae95fe3b204f9312c9c36d2ff")
    set_property(SOURCE native_image38.cpp APPEND PROPERTY COMPILE_DEFINITIONS BUZZ_IMAGE38_UPDATE_102=1)
elseif(NOT buzz_image38_sha STREQUAL "00fe5f4f232b2824c477a43c478d2c24c32cbfd502fa3421969f056874213474")
    message(WARNING "Native image 38: lifted buzz_job_39d9 changed (${buzz_image38_sha}); native job disabled")
    return()
endif()
set_property(SOURCE "${buzz_image38_source}" APPEND PROPERTY COMPILE_DEFINITIONS
    buzz_job_39d9_spu_func_00000010=buzz_job_39d9_spu_func_00000010_retained)
target_sources(${PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/native_image38.cpp")
message(STATUS "Native image 38: enabled")
