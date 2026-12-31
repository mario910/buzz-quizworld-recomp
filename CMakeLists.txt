cmake_minimum_required(VERSION 3.24)
project(BuzzRecomp LANGUAGES NONE)

# Each title configures its own generated SDK runtime. Sharing one SDK
# target would let the last configured game replace the other's sources.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
include(cmake/BuzzOnline.cmake)
include(games/BuildGame.cmake)
add_subdirectory(games/quizworld)
add_subdirectory(games/quiztv)
