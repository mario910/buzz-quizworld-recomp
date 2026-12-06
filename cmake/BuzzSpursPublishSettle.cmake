# Let a signal job finish publishing before a PPU event-flag wait reads it.
#
# The game's job-list manager ends every job-chain lap with a small signal job
# (SPU image 32, `buzz_signal`) that sets the chain's bit in the per-frame
# flag and then bit 0 of the chain slot's own flag (slot + 0x600): two
# separate atomics, about 15 us apart. The PPU frame waiter (0x267F00) drops a
# frame bit no slot waits for; the dependency setup (0x269828) registers a
# consumer on the frame bit when the producer's slot bit is not set yet. A
# PPU that sees the frame bit before the slot bit therefore loses the
# completion for good and the frame deadlocks (the intermittent Android boot
# hang). On a PS3 the PPU is woken by an SPU event long after both atomics;
# here the PPU polls guest memory and wakes on the first one, and Android may
# preempt the host thread running the job between the two.
#
# With this patch the job dispatcher counts signal jobs in flight, and
# EventFlagWait (when about to return), TryWait and the native busy probe
# re-read the flag after any in-flight signal job has finished. They release
# the event-flag lock while waiting (the job's commit hook takes it) and give
# up after 5 ms, so a stuck job cannot stall a waiter. SPURS_PUBLISH_IMAGE
# selects the image (default 32, -1 disables).
option(BUZZ_SPURS_PUBLISH_SETTLE "Let signal jobs finish publishing before PPU event-flag waits read them" OFF)
if(NOT BUZZ_SPURS_PUBLISH_SETTLE)
    return()
endif()

# Copy one ps3recomp_runtime source, apply exact replacements, swap it in.
function(buzz_publish_patch suffix output_name)
    set(pairs ${ARGN})
    get_target_property(sources ps3recomp_runtime SOURCES)
    set(input "")
    foreach(source IN LISTS sources)
        if(source MATCHES "${suffix}$")
            set(input "${source}")
        endif()
    endforeach()
    if(NOT input)
        message(FATAL_ERROR "SPURS publish settle: ${suffix} is not a ps3recomp_runtime source")
    endif()
    set(path "${input}")
    if(NOT IS_ABSOLUTE "${path}")
        set(path "${PS3RECOMP_DIR}/${path}")
    endif()
    file(READ "${path}" text)
    string(REPLACE "\r\n" "\n" text "${text}")
    list(LENGTH pairs count)
    math(EXPR last "${count} - 1")
    foreach(index RANGE 0 ${last} 2)
        math(EXPR next "${index} + 1")
        list(GET pairs ${index} anchor_file)
        list(GET pairs ${next} replacement_file)
        file(READ "${anchor_file}" anchor)
        file(READ "${replacement_file}" replacement)
        string(REPLACE "\r\n" "\n" anchor "${anchor}")
        string(REPLACE "\r\n" "\n" replacement "${replacement}")
        string(FIND "${text}" "${anchor}" first)
        string(FIND "${text}" "${anchor}" final REVERSE)
        if(first LESS 0 OR NOT first EQUAL final)
            message(FATAL_ERROR "SPURS publish settle: ${suffix} no longer matches ${anchor_file}")
        endif()
        string(REPLACE "${anchor}" "${replacement}" text "${text}")
    endforeach()
    set(output "${CMAKE_CURRENT_BINARY_DIR}/${output_name}")
    set(previous "")
    if(EXISTS "${output}")
        file(READ "${output}" previous)
    endif()
    if(NOT previous STREQUAL text)
        file(WRITE "${output}" "${text}")  # verbatim: no @/${} substitution
    endif()
    foreach(property IN ITEMS COMPILE_DEFINITIONS COMPILE_OPTIONS INCLUDE_DIRECTORIES)
        get_source_file_property(value "${input}" TARGET_DIRECTORY ps3recomp_runtime ${property})
        if(value AND NOT value STREQUAL "NOTFOUND")
            set_property(SOURCE "${output}" TARGET_DIRECTORY ps3recomp_runtime APPEND PROPERTY ${property} ${value})
        endif()
    endforeach()
    get_filename_component(directory "${path}" DIRECTORY)
    set_property(SOURCE "${output}" TARGET_DIRECTORY ps3recomp_runtime APPEND PROPERTY INCLUDE_DIRECTORIES "${directory}")
    list(REMOVE_ITEM sources "${input}")
    set_property(TARGET ps3recomp_runtime PROPERTY SOURCES "${sources}")
    target_sources(ps3recomp_runtime PRIVATE "${output}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
    message(STATUS "SPURS publish settle: ${path} -> ${output}")
endfunction()

set(patches "${CMAKE_CURRENT_LIST_DIR}/spurs_publish_settle")
buzz_publish_patch("runtime/spu/spu_workload\\.c" buzz_spu_workload_publish.c
    "${patches}/dispatch.anchor" "${patches}/dispatch.replacement")
buzz_publish_patch("libs/spurs/cellSpurs\\.c" buzz_cellspurs_publish.c
    "${patches}/helper.anchor" "${patches}/helper.replacement"
    "${patches}/wait.anchor" "${patches}/wait.replacement"
    "${patches}/trywait.anchor" "${patches}/trywait.replacement"
    "${patches}/probe.anchor" "${patches}/probe.replacement")
