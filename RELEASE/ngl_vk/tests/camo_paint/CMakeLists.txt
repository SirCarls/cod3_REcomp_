# The camo paint's own check (README.md): painted squares, drawn off screen, against the sums worked out by hand.
#
#   cmake -S ngl_vk/tests/camo_paint -B <build folder> && cmake --build <build folder> && ctest --test-dir <build folder>
#
# It needs a Vulkan driver; a software one will do. Nothing here is part of a game's build.
cmake_minimum_required(VERSION 3.20)
project(ngl_vk_camo_paint_test C CXX)

set(RENDERER "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "The renderer (an ngl_vk folder) the test is built with")
add_subdirectory("${RENDERER}" renderer)

add_executable(camo_paint_test camo_paint_test.cpp)
target_link_libraries(camo_paint_test PRIVATE ngl_vk ${CMAKE_DL_LIBS})
set_target_properties(camo_paint_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_compile_options(camo_paint_test PRIVATE -Wall -Wextra)

enable_testing()
add_test(NAME camo_paint COMMAND camo_paint_test)
