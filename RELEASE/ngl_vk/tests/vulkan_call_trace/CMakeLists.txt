# The Vulkan call check of the shared renderer, as a small project of its own (README.md): a Vulkan loader that writes
# down every call, a program that starts the renderer in every way the games do, and one that plays made-up games which
# use everything the renderer offers.
#
#   cmake -S ngl_vk/tests/vulkan_call_trace -B <build folder> && cmake --build <build folder>
#   ctest --test-dir <build folder>          (needs a Vulkan driver; a software one will do)
#
# Nothing here is part of a game's build. Linux only: the Windows build is the same source, and makes the same calls.
cmake_minimum_required(VERSION 3.20)
project(ngl_vk_vulkan_call_trace C CXX)

set(RENDERER "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "The renderer (an ngl_vk folder) every_start is built with")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_file(VULKAN_REGISTRY vk.xml PATHS /usr/share/vulkan/registry REQUIRED)
find_library(SYSTEM_VULKAN_LOADER NAMES libvulkan.so.1 REQUIRED)
add_subdirectory("${RENDERER}" renderer)

# Every function the renderer uses, with what its parameters point at written out.
set(TRACED_CALLS "${CMAKE_CURRENT_BINARY_DIR}/generated/traced_calls.inc")
add_custom_command(
    OUTPUT "${TRACED_CALLS}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
    COMMAND Python3::Interpreter -B "${CMAKE_CURRENT_SOURCE_DIR}/make_traced_calls.py" "${VULKAN_REGISTRY}"
            "${RENDERER}/src" "${TRACED_CALLS}"
    DEPENDS make_traced_calls.py "${RENDERER}/src/ngl_vk_functions.h"
    COMMENT "Writing the traced version of every Vulkan function the renderer calls")

# libvulkan.so.1 in a folder of its own: programs find it there through LD_LIBRARY_PATH.
add_library(tracing_loader SHARED tracing_loader.cpp "${TRACED_CALLS}")
set_target_properties(tracing_loader PROPERTIES OUTPUT_NAME vulkan SUFFIX .so.1 NO_SONAME ON
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/loader" CXX_VISIBILITY_PRESET hidden)
target_include_directories(tracing_loader PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(tracing_loader PRIVATE SYSTEM_VULKAN_LOADER="${SYSTEM_VULKAN_LOADER}")
target_link_libraries(tracing_loader PRIVATE ${CMAKE_DL_LIBS})

add_executable(every_start every_start.cpp)
add_executable(made_up_game made_up_game.cpp)
add_executable(every_start_with_a_moved_corner every_start.cpp)
target_compile_definitions(every_start_with_a_moved_corner PRIVATE MOVE_ONE_CORNER)
foreach(program every_start every_start_with_a_moved_corner made_up_game)
    target_link_libraries(${program} PRIVATE ngl_vk ${CMAKE_DL_LIBS})
endforeach()

foreach(target tracing_loader every_start every_start_with_a_moved_corner made_up_game)
    set_target_properties(${target} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
    # (Vulkan's structures are filled in by name after their first member)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
endforeach()

# The check's own tests: the same program twice makes the same calls, and one changed corner is noticed.
enable_testing()
function(add_comparison name before after)      # and the programs' arguments; OPTIONS ... for compare_calls.py
    cmake_parse_arguments(PARSE_ARGV 3 COMPARE "" "" "OPTIONS")
    add_test(NAME ${name} COMMAND Python3::Interpreter -B "${CMAKE_CURRENT_SOURCE_DIR}/compare_calls.py"
        "${CMAKE_CURRENT_BINARY_DIR}/loader" "${CMAKE_CURRENT_BINARY_DIR}/tests/${name}" ${COMPARE_OPTIONS}
        $<TARGET_FILE:${before}> $<TARGET_FILE:${after}> ${COMPARE_UNPARSED_ARGUMENTS})
    set_tests_properties(${name} PROPERTIES
        PASS_REGULAR_EXPRESSION "CALLS VERDICT: the same calls with the same data")
endfunction()
foreach(way own own_with_everything own_twice window window_without_surface borrowed)
    add_comparison(${way}_makes_the_same_calls_twice every_start every_start ${way})
endforeach()
foreach(way own window borrowed)
    add_comparison(made_up_game_${way}_makes_the_same_calls_twice made_up_game made_up_game ${way} 1 10 OUT/cache
                   OPTIONS --no-drawing)
endforeach()
foreach(way own window borrowed)
    add_comparison(made_up_game_${way}_at_other_scales_makes_the_same_calls_twice made_up_game made_up_game
                   ${way} 2 20 OUT/cache scaled OPTIONS --no-drawing)
endforeach()
add_comparison(made_up_game_without_memory_makes_the_same_calls_twice made_up_game made_up_game window 14 10 OUT/cache
               OPTIONS --no-drawing --refuse 151)
add_comparison(a_moved_corner_is_noticed every_start every_start_with_a_moved_corner own)
set_tests_properties(a_moved_corner_is_noticed PROPERTIES
    PASS_REGULAR_EXPRESSION "piece [0-9]+ differs.*CALLS VERDICT: THE CALLS DIFFER")
