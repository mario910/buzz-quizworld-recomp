cmake_minimum_required(VERSION 3.24)
project(BuzzRecomp LANGUAGES NONE)

# Each title configures its own generated SDK runtime. Sharing one SDK
# target would let the last configured game replace the other's sources.
find_program(PORT_PREPARATION_EXECUTABLE NAMES BuzzPrepare REQUIRED
    HINTS "${CMAKE_BINARY_DIR}/prep" "${CMAKE_BINARY_DIR}/prep/Release"
    DOC "Native BuzzPrepare host executable")
set(profile_catalog "${CMAKE_SOURCE_DIR}/config/game-profiles.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${profile_catalog}" "${PORT_PREPARATION_EXECUTABLE}")
file(SHA256 "${profile_catalog}" expected_catalog)
execute_process(COMMAND "${PORT_PREPARATION_EXECUTABLE}" --catalog hash
    OUTPUT_VARIABLE compiled_catalog OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
if(NOT compiled_catalog STREQUAL expected_catalog)
    message(FATAL_ERROR "The profile catalog changed. Rebuild BuzzPrepare for this checkout.")
endif()
include(cmake/BuzzOnline.cmake)
include(games/BuildGame.cmake)
add_subdirectory(games/quizworld)
add_subdirectory(games/quiztv)
