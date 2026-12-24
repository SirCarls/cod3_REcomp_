# glyphkit: the button glyphs every game in the project shares (include/glyphkit/glyphkit.h). [glyph-suite] 2026-12-01
# C++17 inside, a C interface for every game (C and C++). No game data, no SDK. A game adds it with
# cmake/Glyphkit.cmake (see there).
cmake_minimum_required(VERSION 3.20)
project(glyphkit CXX C)

include("${CMAKE_CURRENT_LIST_DIR}/cmake/Glyphkit.cmake")

if(NOT TARGET glyphkit)
    add_library(glyphkit STATIC
        src/glyphkit.cpp
        src/canvas.cpp
        src/palette.cpp
        src/font.cpp
        src/sets_common.cpp
        src/sets_xbox.cpp
        src/sets_playstation.cpp
        src/sets_nintendo.cpp
        src/sets_steamdeck.cpp
        src/sets_generic.cpp
        src/sets_keyboard.cpp
        src/png.cpp)
    add_library(glyphkit::glyphkit ALIAS glyphkit)
    target_include_directories(glyphkit PUBLIC "${CMAKE_CURRENT_LIST_DIR}/include")
    set_target_properties(glyphkit PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON POSITION_INDEPENDENT_CODE ON)
endif()

option(GLYPHKIT_BUILD_TESTS "Build glyphkit's own tests and the preview sheet tool" OFF)
if(GLYPHKIT_BUILD_TESTS)
    enable_testing()
    add_executable(glyphkit_test tests/test_glyphkit.c)
    glyphkit_link_c(glyphkit_test)
    set_target_properties(glyphkit_test PROPERTIES C_STANDARD 11)
    add_test(NAME glyphkit_test COMMAND glyphkit_test)
    # The project rule: any frame rate. The rainbow and the cache at 20, 30, 60, 144 and 1000 fps.
    add_executable(glyphkit_test_frame_rate tests/test_frame_rate.c)
    glyphkit_link_c(glyphkit_test_frame_rate)
    set_target_properties(glyphkit_test_frame_rate PROPERTIES C_STANDARD 11)
    add_test(NAME glyphkit_test_frame_rate COMMAND glyphkit_test_frame_rate)
    # Every set, every button, several sizes and every look, written as PNG pictures (tools/sheet.cpp).
    add_executable(glyphkit_sheet tools/sheet.cpp)
    target_link_libraries(glyphkit_sheet PRIVATE glyphkit::glyphkit)
    set_target_properties(glyphkit_sheet PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
    if(MINGW)
        target_link_options(glyphkit_sheet PRIVATE -static-libstdc++ -static-libgcc)
    endif()
endif()
