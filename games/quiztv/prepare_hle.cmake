# Old probe directories lack the native import table. Supply it before the
# pinned SDK decides whether it needs its own table generator.
set(table "${RECOMP_DIR}/ppu_hle_nids.cpp")
if(NOT EXISTS "${table}")
    execute_process(COMMAND "${PORT_PREPARATION_EXECUTABLE}" --generate-hle-nids
        "${PS3RECOMP_DIR}" --out "${table}" COMMAND_ERROR_IS_FATAL ANY)
endif()
