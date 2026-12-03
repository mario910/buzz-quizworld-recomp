# Shorter lock-line critical section for SPU GETLLAR (Android).
#
# Every SPU atomic and every coherent PPU store share one global spinlock
# (spu_coherency.c). On the AYN Thor, 3% of all CPU samples spin in it. Android
# loads libmain with dlopen, so each _Thread_local access is a call into the
# linker's dynamic TLS resolver; two of them sat inside the GETLLAR critical
# section, extending every holder's time while the other threads spin:
#   - spu_coh_holderless() reads a thread-local flag that only its own thread
#     changes, so reading it just before the lock gives the same value;
#   - the "[spu-spin]" diagnostic counts repeats of one line per thread and only
#     logs; moved after the unlock it sees the same per-thread sequence. Its
#     printed line head may be a moment later than the reserved copy.
# The reservation, both 128-byte copies and the snapshot stay under the lock.
option(BUZZ_SPU_ATOMIC_LOCK_TRIM "Move thread-local work out of the GETLLAR lock-line critical section" OFF)
if(NOT BUZZ_SPU_ATOMIC_LOCK_TRIM)
    return()
endif()
get_target_property(atomic_lock_sources ps3recomp_runtime SOURCES)
set(atomic_lock_input "")
foreach(source IN LISTS atomic_lock_sources)
    if(source MATCHES "\\.c$" AND (source MATCHES "spu_channel" OR source MATCHES "dma"))
        file(READ "${source}" candidate_text)
        string(FIND "${candidate_text}" "static int spu_mfc_atomic(spu_context* ctx, uint32_t cmd)" candidate_at)
        if(NOT candidate_at LESS 0)
            set(atomic_lock_input "${source}")
            set(atomic_lock_text "${candidate_text}")
        endif()
    endif()
endforeach()
if(NOT atomic_lock_input)
    message(FATAL_ERROR "SPU atomic lock trim: no compiled source defines spu_mfc_atomic")
endif()
string(REPLACE "\r\n" "\n" atomic_lock_text "${atomic_lock_text}")
set(reserve_old "        spu_lockline_lock();\n        /* Tell the PPU store paths this line is live, so a store into it goes\n         * through the lock and raises SPU_EVENT_LR here instead of landing\n         * unannounced. Nothing else about this transaction changes. */\n        spu_coh_reserve(spu_coh_holderless() ? NULL : ctx, ea);")
set(reserve_new "        spu_context* const buzz_reserve_holder = spu_coh_holderless() ? NULL : ctx;\n        spu_lockline_lock();\n        /* Tell the PPU store paths this line is live, so a store into it goes\n         * through the lock and raises SPU_EVENT_LR here instead of landing\n         * unannounced. Nothing else about this transaction changes. */\n        spu_coh_reserve(buzz_reserve_holder, ea);")
set(spin_old "        { static SPU_THREAD_LOCAL uint32_t t_ea; static SPU_THREAD_LOCAL unsigned long t_n;\n          if (ea != t_ea) { t_ea = ea; t_n = 0; }\n          else if (++t_n == 4000000) {")
set(unlock_after_spin "          } }\n        spu_lockline_unlock();")
foreach(anchor IN ITEMS "${reserve_old}" "${spin_old}" "${unlock_after_spin}")
    string(FIND "${atomic_lock_text}" "${anchor}" anchor_at)
    string(FIND "${atomic_lock_text}" "${anchor}" anchor_last REVERSE)
    if(anchor_at LESS 0 OR NOT anchor_at EQUAL anchor_last)
        message(FATAL_ERROR "SPU atomic lock trim no longer matches spu_mfc_atomic")
    endif()
endforeach()
string(REPLACE "${reserve_old}" "${reserve_new}" atomic_lock_text "${atomic_lock_text}")
# Unlock first, then run the thread-local diagnostic unchanged.
string(REPLACE "${spin_old}" "        spu_lockline_unlock();\n${spin_old}" atomic_lock_text "${atomic_lock_text}")
string(REPLACE "${unlock_after_spin}" "          } }" atomic_lock_text "${atomic_lock_text}")
set(atomic_lock_output "${CMAKE_CURRENT_BINARY_DIR}/buzz_spu_atomic_lock.c")
file(CONFIGURE OUTPUT "${atomic_lock_output}" CONTENT "${atomic_lock_text}" @ONLY)
get_source_file_property(atomic_lock_definitions "${atomic_lock_input}" TARGET_DIRECTORY ps3recomp_runtime COMPILE_DEFINITIONS)
get_source_file_property(atomic_lock_options "${atomic_lock_input}" TARGET_DIRECTORY ps3recomp_runtime COMPILE_OPTIONS)
get_source_file_property(atomic_lock_includes "${atomic_lock_input}" TARGET_DIRECTORY ps3recomp_runtime INCLUDE_DIRECTORIES)
list(REMOVE_ITEM atomic_lock_sources "${atomic_lock_input}")
set_property(TARGET ps3recomp_runtime PROPERTY SOURCES "${atomic_lock_sources}")
target_sources(ps3recomp_runtime PRIVATE "${atomic_lock_output}")
foreach(property IN ITEMS DEFINITIONS OPTIONS INCLUDES)
    if(NOT atomic_lock_${property} STREQUAL "NOTFOUND" AND atomic_lock_${property})
        if(property STREQUAL "DEFINITIONS")
            set_property(SOURCE "${atomic_lock_output}" TARGET_DIRECTORY ps3recomp_runtime APPEND PROPERTY COMPILE_DEFINITIONS ${atomic_lock_DEFINITIONS})
        elseif(property STREQUAL "OPTIONS")
            set_property(SOURCE "${atomic_lock_output}" TARGET_DIRECTORY ps3recomp_runtime APPEND PROPERTY COMPILE_OPTIONS ${atomic_lock_OPTIONS})
        else()
            set_property(SOURCE "${atomic_lock_output}" TARGET_DIRECTORY ps3recomp_runtime APPEND PROPERTY INCLUDE_DIRECTORIES ${atomic_lock_INCLUDES})
        endif()
    endif()
endforeach()
# The SDK's own directory resolves this file's relative includes.
get_filename_component(atomic_lock_input_dir "${PS3RECOMP_DIR}/runtime/spu/spu_channels.c" DIRECTORY)
set_property(SOURCE "${atomic_lock_output}" TARGET_DIRECTORY ps3recomp_runtime APPEND PROPERTY INCLUDE_DIRECTORIES "${atomic_lock_input_dir};${CMAKE_CURRENT_SOURCE_DIR}")
message(STATUS "SPU atomic lock trim: ${atomic_lock_input} -> ${atomic_lock_output}")
