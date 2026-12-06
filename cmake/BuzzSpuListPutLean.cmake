# Lean PUT for DMA list elements (PUTL/PUTLB/PUTLF).
#
# mfc_do_transfer already copies list GET elements through the lean path, but
# every list PUT element went through mfc_do_transfer_full. The CRI MPEG
# decoder for the studio monitors writes each finished macroblock row with a
# PUTL (LS 0x17F58 in the EU 1.00 image at 0x80A080): on the AYN Thor that
# function and the full path under it were 21% of the decoder's CPU time.
#
# The added branch uses exactly the conditions and body of the existing lean
# single PUT (mfc_submit_lean): release fence, the same reserved-line
# coherence handling, put hook/notify and observer. Anything the lean single
# PUT leaves to the full path (diagnostics enabled, watched LS, the Bink sync
# watch, uncommitted or low addresses, misaligned sizes) still goes there. Tag
# completion stays with the list runner.
option(BUZZ_SPU_LIST_PUT_LEAN "Copy DMA list PUT elements through the lean PUT path" OFF)
if(NOT BUZZ_SPU_LIST_PUT_LEAN)
    return()
endif()
get_target_property(list_put_sources ps3recomp_runtime SOURCES)
set(list_put_input "")
foreach(source IN LISTS list_put_sources)
    if(source MATCHES "\\.c$" AND (source MATCHES "spu_channel" OR source MATCHES "dma" OR source MATCHES "atomic_lock"))
        file(READ "${source}" candidate_text)
        string(FIND "${candidate_text}" "static int spu_mfc_atomic(spu_context* ctx, uint32_t cmd)" candidate_at)
        if(NOT candidate_at LESS 0)
            set(list_put_input "${source}")
            set(list_put_channels "${candidate_text}")
        endif()
    endif()
endforeach()
if(NOT list_put_input)
    message(FATAL_ERROR "SPU list PUT: no compiled source defines spu_mfc_atomic")
endif()
string(REPLACE "\r\n" "\n" list_put_channels "${list_put_channels}")
# Which DMA header does that copy include (the SDK one, or the DMA diagnostics copy)?
string(REGEX MATCH "#include \"([^\"]*spu_dma\\.h)\"" list_put_include "${list_put_channels}")
set(list_put_header_ref "${CMAKE_MATCH_1}")
if(NOT list_put_header_ref)
    message(FATAL_ERROR "SPU list PUT: the channel source does not include spu_dma.h")
endif()
if(IS_ABSOLUTE "${list_put_header_ref}")
    set(list_put_header "${list_put_header_ref}")
else()
    set(list_put_header "${PS3RECOMP_DIR}/runtime/spu/${list_put_header_ref}")
endif()
file(READ "${list_put_header}" list_put_text)
string(REPLACE "\r\n" "\n" list_put_text "${list_put_text}")
set(list_put_anchor "            mfc_get_bytes(spu, lsa, (uint32_t)ea, size);\n            return 0;\n        }\n    }\n#endif\n    return mfc_do_transfer_full(spu, lsa, ea, size, cmd);")
string(FIND "${list_put_text}" "${list_put_anchor}" list_put_at)
string(FIND "${list_put_text}" "${list_put_anchor}" list_put_last REVERSE)
if(list_put_at LESS 0 OR NOT list_put_at EQUAL list_put_last)
    message(FATAL_ERROR "SPU list PUT no longer matches mfc_do_transfer")
endif()
set(list_put_branch [=[
            mfc_get_bytes(spu, lsa, (uint32_t)ea, size);
            return 0;
        }
    }
    if (cmd >= MFC_PUT_CMD && cmd <= MFC_PUTF_CMD && mfc_lean_enabled() && vm_base &&
        size && size <= MFC_MAX_DMA_SIZE && (size < 16 || !(size & 15u)) &&
        !((lsa ^ (uint32_t)ea) & 15u) && lsa <= SPU_LS_MASK && (uint64_t)lsa + size <= (uint64_t)SPU_LS_SIZE &&
        !(ea >> 32) && (uint32_t)ea >= 0x10000u && (uint64_t)(uint32_t)ea + size <= 0x100000000ull &&
        mfc_ea_range_committed(ea, size)) {
        extern int g_spu_ls_watch_n;
        extern uint32_t g_barrier_sync_watch;
        const uint32_t e = (uint32_t)ea;
        if (!g_spu_ls_watch_n && !g_barrier_sync_watch && !(lsa == 0xA00u && e == 0x30023680u)) {
            extern void (*g_spu_dma_observer)(spu_context*, uint32_t, uint32_t, uint32_t, uint32_t, const void*);
            uint8_t* ls_ptr = &spu->ls[lsa];
            uint8_t* ea_ptr = vm_base + e;
            /* Body of the lean single PUT in mfc_submit_lean. */
            __atomic_thread_fence(__ATOMIC_RELEASE);
            const uint32_t a0 = e & ~127u, a1 = (e + size - 1u) & ~127u;
            if (spu_coh_span_reserved(a0, a1)) {
                spu_lockline_lock();
                memcpy(ea_ptr, ls_ptr, size);
                for (uint32_t a = a0; ; a += 128u) {
                    if (spu_coh_is_reserved(a)) spu_coh_notify_write_except(a, spu);
                    if (a == a1) break;
                }
                spu_lockline_unlock();
            } else {
                mfc_lean_copy(ea_ptr, ls_ptr, size);
                if (spu_coh_span_reserved(a0, a1)) {
                    for (uint32_t a = a0; ; a += 128u) {
                        if (spu_coh_is_reserved(a)) {
                            spu_lockline_lock();
                            spu_coh_notify_write_except(a, spu);
                            spu_lockline_unlock();
                        }
                        if (a == a1) break;
                    }
                }
            }
            { extern void (*g_spu_put_hook)(uint32_t ea, uint32_t size);
              if (g_spu_put_hook) g_spu_put_hook(e, size); }
            { extern void (*g_spu_put_notify)(uint32_t ea, uint32_t size);
              if (g_spu_put_notify) g_spu_put_notify(e, size); }
            if (g_spu_dma_observer) g_spu_dma_observer(spu, 2, lsa, e, size, ls_ptr);
            return 0;
        }
    }
#endif
    return mfc_do_transfer_full(spu, lsa, ea, size, cmd);]=])
string(REPLACE "${list_put_anchor}" "${list_put_branch}" list_put_text "${list_put_text}")
# Windows: the SDK keeps the whole lean path off there, because only the full
# PUT path wakes a PPU thread parked in a registered usleep wait site
# (sys_timer.c, WakeByAddressAll on g_ppu_wake_ea). Give the lean single PUT
# and the list PUT branch the same wake and lift both gates. SPU_DMA_FULL=1
# still selects the full path at run time; SPU_DMA_LOG builds keep it.
if(WIN32)
    set(lean_wake_tail [=[
#ifdef _WIN32
        { extern volatile uint32_t g_ppu_wake_ea[2]; extern volatile long g_ppu_wake_count_dma;
          for (int k = 0; k < 2; ++k) {
              const uint32_t w = g_ppu_wake_ea[k];
              if (w - e < size) { _InterlockedIncrement(&g_ppu_wake_count_dma); WakeByAddressAll(vm_base + w); }
          } }
#endif
]=])
    foreach(lean_hook IN ITEMS "\n          if (g_spu_put_hook) g_spu_put_hook(e, size); }\n"
                               "\n              if (g_spu_put_hook) g_spu_put_hook(e, size); }\n")
        string(FIND "${list_put_text}" "${lean_hook}" lean_at)
        string(FIND "${list_put_text}" "${lean_hook}" lean_last REVERSE)
        if(lean_at LESS 0 OR NOT lean_at EQUAL lean_last)
            message(FATAL_ERROR "SPU lean DMA (Windows): PUT hook anchor changed")
        endif()
        string(REPLACE "${lean_hook}" "${lean_hook}${lean_wake_tail}" list_put_text "${list_put_text}")
    endforeach()
    foreach(lean_gate IN ITEMS "#if !defined(_WIN32) && !defined(SPU_DMA_LOG)\n"
                               "#if defined(_WIN32) || defined(SPU_DMA_LOG)\n        v = 0;")
        string(FIND "${list_put_text}" "${lean_gate}" lean_at)
        string(FIND "${list_put_text}" "${lean_gate}" lean_last REVERSE)
        if(lean_at LESS 0 OR NOT lean_at EQUAL lean_last)
            message(FATAL_ERROR "SPU lean DMA (Windows): gate changed")
        endif()
    endforeach()
    string(REPLACE "#if !defined(_WIN32) && !defined(SPU_DMA_LOG)\n" "#if !defined(SPU_DMA_LOG)\n" list_put_text "${list_put_text}")
    string(REPLACE "#if defined(_WIN32) || defined(SPU_DMA_LOG)\n        v = 0;" "#if defined(SPU_DMA_LOG)\n        v = 0;" list_put_text "${list_put_text}")
endif()
set(list_put_directory "${CMAKE_CURRENT_BINARY_DIR}/buzz_list_put")
file(MAKE_DIRECTORY "${list_put_directory}")
file(CONFIGURE OUTPUT "${list_put_directory}/spu_dma.h" CONTENT "${list_put_text}" @ONLY)
string(REPLACE "${list_put_include}" "#include \"${list_put_directory}/spu_dma.h\"" list_put_channels "${list_put_channels}")
set(list_put_output "${CMAKE_CURRENT_BINARY_DIR}/buzz_spu_list_put.c")
file(CONFIGURE OUTPUT "${list_put_output}" CONTENT "${list_put_channels}" @ONLY)
foreach(property IN ITEMS COMPILE_DEFINITIONS COMPILE_OPTIONS INCLUDE_DIRECTORIES)
    get_source_file_property(list_put_value "${list_put_input}" TARGET_DIRECTORY ps3recomp_runtime ${property})
    if(list_put_value AND NOT list_put_value STREQUAL "NOTFOUND")
        set_property(SOURCE "${list_put_output}" TARGET_DIRECTORY ps3recomp_runtime APPEND PROPERTY ${property} ${list_put_value})
    endif()
endforeach()
set_property(SOURCE "${list_put_output}" TARGET_DIRECTORY ps3recomp_runtime APPEND PROPERTY
    INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/runtime/spu;${CMAKE_CURRENT_SOURCE_DIR}")
list(REMOVE_ITEM list_put_sources "${list_put_input}")
set_property(TARGET ps3recomp_runtime PROPERTY SOURCES "${list_put_sources}")
target_sources(ps3recomp_runtime PRIVATE "${list_put_output}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${list_put_header}")
message(STATUS "SPU list PUT lean: ${list_put_input} -> ${list_put_output}")
