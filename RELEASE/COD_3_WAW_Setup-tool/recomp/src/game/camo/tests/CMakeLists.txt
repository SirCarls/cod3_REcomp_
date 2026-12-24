# The camo classes' own tests. They are not part of the game's build and need nothing but a C++ compiler:
#
#   cmake -S src/game/camo/tests -B out/camo-tests
#   cmake --build out/camo-tests
#   out/camo-tests/camo_tests
#
# The same build makes make_proof_camos, which writes large made-up camos for a proof run in the real game, and
# describe_camo, which says what the game's own reader makes of any .c3camo file.
#
# -DCAMO_TESTS_CHECKED=ON builds them with the compiler's memory and undefined-behaviour checkers, and
# -DCAMO_TESTS_THREAD_CHECKED=ON with its thread checker (both slower; GCC and Clang only; one at a time).
cmake_minimum_required(VERSION 3.20)
project(camo_tests CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
option(CAMO_TESTS_CHECKED "Build with the address and undefined-behaviour checkers" OFF)
option(CAMO_TESTS_THREAD_CHECKED "Build with the thread checker" OFF)

include(${CMAKE_CURRENT_SOURCE_DIR}/../sources.cmake)
find_package(Threads REQUIRED)

add_executable(camo_tests
    ${COD3_CAMO_SOURCES}
    camo_file_builder.cpp
    counting_texture_maker.cpp
    test_blocks.cpp
    test_camo_file.cpp
    test_choices_and_motion.cpp
    test_loader.cpp
    test_main.cpp
    test_picture_preparer.cpp
    test_store.cpp
    test_system.cpp
)
# Made-up large camos for a proof run in the real game (make_proof_camos <folder>; see the file's first lines).
add_executable(make_proof_camos
    ${COD3_CAMO_SOURCES}
    camo_file_builder.cpp
    make_proof_camos.cpp
)
# What the game makes of a .c3camo file, by the game's own reader (describe_camo <file>...; see its first lines).
add_executable(describe_camo
    ${COD3_CAMO_SOURCES}
    describe_camo.cpp
)

foreach(program camo_tests make_proof_camos describe_camo)
  # The classes include each other as "game/camo/<file>", as they do inside the game.
  target_include_directories(${program} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
  target_link_libraries(${program} PRIVATE Threads::Threads)
  if(MSVC)
    target_compile_options(${program} PRIVATE /W4)
  else()
    target_compile_options(${program} PRIVATE -Wall -Wextra)
  endif()
  if(CAMO_TESTS_CHECKED)
    target_compile_options(${program} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(${program} PRIVATE -fsanitize=address,undefined)
  endif()
  if(CAMO_TESTS_THREAD_CHECKED)
    target_compile_options(${program} PRIVATE -fsanitize=thread -fno-omit-frame-pointer)
    target_link_options(${program} PRIVATE -fsanitize=thread)
  endif()
endforeach()
