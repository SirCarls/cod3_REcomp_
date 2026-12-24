# The pipeline cache file's own test, as a small project of its own: it builds the renderer from this source tree
# (../..) and a program that starts it twice with a cache file in a folder of the test's.
#
#   cmake -S ngl_vk/tests/pipeline_cache_file -B <build folder> && cmake --build <build folder>
#   ctest --test-dir <build folder>          (needs a Vulkan driver; a software one will do)
#
# The frame replay check (../frame_replay) cannot show this part of the renderer: a replay never reads or writes
# a cache file. Nothing here is part of a game's build.
cmake_minimum_required(VERSION 3.20)
project(ngl_vk_pipeline_cache_file C CXX)

add_subdirectory(../.. renderer)

add_executable(two_starts_with_a_cache_file two_starts.cpp)
set_target_properties(two_starts_with_a_cache_file PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_compile_options(two_starts_with_a_cache_file PRIVATE -Wall -Wextra)
target_link_libraries(two_starts_with_a_cache_file PRIVATE ngl_vk ${CMAKE_DL_LIBS})

enable_testing()
add_test(NAME cache_file_of_one_start_is_read_by_the_next
    COMMAND "${CMAKE_COMMAND}" -DPROGRAM=$<TARGET_FILE:two_starts_with_a_cache_file>
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/cache_folder -P "${CMAKE_CURRENT_SOURCE_DIR}/two_starts.cmake")
