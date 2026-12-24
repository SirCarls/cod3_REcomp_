# glyphkit for a game's CMake: GLYPHKIT_DIR and glyphkit_add_library(). [glyph-suite] 2026-12-01
# A game finds this file through GLYPHKIT_DIR, else next to the project's xplat/ folder (as inputkit):
#     if(NOT GLYPHKIT_DIR)
#         get_filename_component(GLYPHKIT_DIR "${XPLAT_DIR}/../glyphkit" ABSOLUTE)
#     endif()
#     include("${GLYPHKIT_DIR}/cmake/Glyphkit.cmake")
#     glyphkit_add_library()
#     target_link_libraries(<game> PRIVATE glyphkit::glyphkit)   # C++ game
#     glyphkit_link_c(<game>)                                     # C game (links as C++)
include_guard(GLOBAL)
get_filename_component(_glyphkit_dir "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(GLYPHKIT_DIR "${_glyphkit_dir}" CACHE PATH "The project's glyphkit/ folder (the button glyphs every game shares)")
unset(_glyphkit_dir)

macro(glyphkit_add_library)
    if(NOT TARGET glyphkit)
        add_subdirectory("${GLYPHKIT_DIR}" "${CMAKE_BINARY_DIR}/glyphkit")
    endif()
endmacro()

function(glyphkit_link_c target)
    target_link_libraries(${target} PRIVATE glyphkit::glyphkit)
    set_target_properties(${target} PROPERTIES LINKER_LANGUAGE CXX)
    # A Windows build of a C game ships no C++ runtime DLL beside it, so the library's runtime is linked in.
    if(MINGW)
        target_link_options(${target} PRIVATE -static-libstdc++ -static-libgcc)
    endif()
endfunction()
