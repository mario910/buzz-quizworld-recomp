# Isolate WAMR's C flags and definitions from Qt and Lua.
FetchContent_Declare(studio_wamr
  URL https://codeload.github.com/bytecodealliance/wasm-micro-runtime/tar.gz/8c18e3f68b16c4bcaf05996b2636f6ed2b4cf629
  URL_HASH SHA256=f147191ad3d47c575d25e3c92d841a70911b005c5e73868f7f91872b35366006
  SOURCE_SUBDIR unused)
FetchContent_MakeAvailable(studio_wamr)
set(WAMR_ROOT_DIR "${studio_wamr_SOURCE_DIR}")
string(TOLOWER "${CMAKE_SYSTEM_NAME}" WAMR_BUILD_PLATFORM)
set(WAMR_BUILD_INTERP 1)
set(WAMR_BUILD_FAST_INTERP 0)
set(WAMR_BUILD_INSTRUCTION_METERING 1)
set(WAMR_BUILD_AOT 0)
set(WAMR_BUILD_JIT 0)
set(WAMR_BUILD_LIBC_BUILTIN 0)
set(WAMR_BUILD_LIBC_WASI 0)
set(WAMR_BUILD_SIMD 0)
# Avoid charging an arbitrarily large memory.fill/copy as one instruction.
set(WAMR_BUILD_BULK_MEMORY 0)
set(WAMR_BUILD_REF_TYPES 0)
# Keep WASMModuleInstanceExtraCommon non-empty in standard C.
set(WAMR_BUILD_MODULE_INST_CONTEXT 1)
set(WAMR_DISABLE_HW_BOUND_CHECK 1)
set(CMAKE_AUTOMOC OFF)
include("${WAMR_ROOT_DIR}/build-scripts/runtime_lib.cmake")
add_library(studio_wasm_vm STATIC ${WAMR_RUNTIME_LIB_SOURCE})
target_include_directories(studio_wasm_vm PUBLIC "${WAMR_ROOT_DIR}/core/iwasm/include")
if(MSVC)
  set_property(TARGET studio_wasm_vm PROPERTY C_STANDARD 11)
endif()
