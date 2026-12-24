# The glove classes' own tests. They are not part of the game's build and need nothing but a C++ compiler:
#
#   cmake -S src/game/gloves/tests -B out/gloves-tests
#   cmake --build out/gloves-tests
#   out/gloves-tests/gloves_tests
#
# The same build makes describe_arms, which says what the game's own reader makes of any .c3arms file.
#
# -DGLOVES_TESTS_CHECKED=ON builds them with the compiler's memory and undefined-behaviour checkers, and
# -DGLOVES_TESTS_THREAD_CHECKED=ON with its thread checker (both slower; GCC and Clang only; one at a time).
cmake_minimum_required(VERSION 3.20)
project(gloves_tests CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
option(GLOVES_TESTS_CHECKED "Build with the address and undefined-behaviour checkers" OFF)
option(GLOVES_TESTS_THREAD_CHECKED "Build with the thread checker" OFF)

set(CAMO_TESTS ${CMAKE_CURRENT_SOURCE_DIR}/../../camo/tests)   # the test kit and the made-up pictures are shared
include(${CMAKE_CURRENT_SOURCE_DIR}/../../camo/sources.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/../sources.cmake)
find_package(Threads REQUIRED)

add_executable(gloves_tests
    ${COD3_CAMO_SOURCES}
    ${COD3_GLOVES_SOURCES}
    ${CAMO_TESTS}/camo_file_builder.cpp
    ${CAMO_TESTS}/counting_texture_maker.cpp
    ${CAMO_TESTS}/test_main.cpp
    made_up_arms.cpp
    made_up_hand.cpp
    made_up_skeleton.cpp
    test_arms_file.cpp
    test_finding_and_pairing.cpp
    test_gloves_system.cpp
    test_rig_and_mover.cpp
    test_space.cpp
)
# What the game makes of a .c3arms file, by the game's own reader (describe_arms <file>...; see its first lines).
add_executable(describe_arms
    ${COD3_CAMO_SOURCES}
    ${COD3_GLOVES_SOURCES}
    describe_arms.cpp
)

foreach(program gloves_tests describe_arms)
  # The classes include each other as "game/gloves/<file>", as they do inside the game.
  target_include_directories(${program} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../.. ${CAMO_TESTS})
  target_link_libraries(${program} PRIVATE Threads::Threads)
  if(MSVC)
    target_compile_options(${program} PRIVATE /W4)
  else()
    target_compile_options(${program} PRIVATE -Wall -Wextra)
  endif()
  if(GLOVES_TESTS_CHECKED)
    target_compile_options(${program} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(${program} PRIVATE -fsanitize=address,undefined)
  endif()
  if(GLOVES_TESTS_THREAD_CHECKED)
    target_compile_options(${program} PRIVATE -fsanitize=thread -fno-omit-frame-pointer)
    target_link_options(${program} PRIVATE -fsanitize=thread)
  endif()
endforeach()
