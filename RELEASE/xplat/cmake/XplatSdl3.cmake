# XplatSdl3.cmake: the SDL3 that gives a game its window, sound and gamepads, for the games that aren't built on the
# ReXGlue SDK (Big Red One, Finest Hour). It is always the SDK's own copy. An SDL3 installed on the PC is never looked
# for, because
#   - it lacks the project's fixes to SDL3 (COD_3_WAW_Setup-tool/patches), so what a player hears and how the mouse
#     moves would depend on what the PC that built the game had installed;
#   - the finished game would need it on every PC it is copied to. The SDK's copy is a static library: it goes into
#     the program.
#
#     include(".../xplat/cmake/XplatSdl3.cmake")
#     xplat_find_sdl3(BRO)                              # defines xplat::sdl3; BRO begins the names of its options
#     target_link_libraries(bro PRIVATE xplat::sdl3)
#
# Whoever configures the build names the copy, in one of two ways:
#     -DSDL3_DIR=<work folder>/rexglue-sdk/out/install/linux-amd64/lib/cmake/SDL3      (mingw/ for Windows)
#     -DBRO_SDL3_INCLUDE_DIR=<folder holding SDL3/SDL.h> -DBRO_SDL3_LIBRARY=<libSDL3.a>
# The setup tool passes the first for Linux and the second for Windows, whose SDL3 it builds itself from the SDK's
# commit. When neither is given, or nothing is there, configuring stops and says what to do.
# [portable-1221] 2026-12-21. Project file, MIT.

# Stops configuring: `problem` in one sentence, then what to pass and why nothing else is taken instead.
function(_xplat_sdl3_stop prefix problem)
    if(WIN32)
        set(preset mingw)
    else()
        set(preset linux-amd64)
    endif()
    message(FATAL_ERROR
        "${problem}\n"
        "This game gets its window, sound and gamepads from the SDL3 of the project's ReXGlue SDK, built into the "
        "program. An SDL3 installed on this PC isn't used: it lacks the project's fixes, and the game would then "
        "need it on every PC.\n"
        "The setup tool makes the SDK and passes its SDL3 by itself. When configuring by hand, pass\n"
        "  -DSDL3_DIR=<work folder>/rexglue-sdk/out/install/${preset}/lib/cmake/SDL3\n"
        "or the header folder and the static library:\n"
        "  -D${prefix}_SDL3_INCLUDE_DIR=<folder holding SDL3/SDL.h> -D${prefix}_SDL3_LIBRARY=<libSDL3.a>")
endfunction()

# xplat::sdl3 from a header folder and a static library.
function(_xplat_sdl3_from_library prefix include_dir library)
    if(NOT include_dir OR NOT library)
        _xplat_sdl3_stop(${prefix}
                         "${prefix}_SDL3_INCLUDE_DIR and ${prefix}_SDL3_LIBRARY belong together, and one is missing.")
    endif()
    if(NOT EXISTS "${include_dir}/SDL3/SDL.h")
        _xplat_sdl3_stop(${prefix} "There is no SDL3/SDL.h in '${include_dir}' (${prefix}_SDL3_INCLUDE_DIR).")
    endif()
    if(NOT EXISTS "${library}")
        _xplat_sdl3_stop(${prefix} "There is no '${library}' (${prefix}_SDL3_LIBRARY).")
    endif()
    if(NOT library MATCHES "\\.(a|lib)$")
        _xplat_sdl3_stop(${prefix} "'${library}' (${prefix}_SDL3_LIBRARY) isn't a static library.")
    endif()
    add_library(xplat_sdl3 STATIC IMPORTED)
    set_target_properties(xplat_sdl3 PROPERTIES IMPORTED_LOCATION "${library}"
                          INTERFACE_INCLUDE_DIRECTORIES "${include_dir}")
    if(WIN32)
        # the system libraries SDL3's own static target names on Windows
        set_property(TARGET xplat_sdl3 PROPERTY INTERFACE_LINK_LIBRARIES kernel32 user32 gdi32 winmm imm32 ole32
                     oleaut32 version uuid advapi32 setupapi shell32 hid dinput8)
    else()
        find_package(Threads REQUIRED)
        set_property(TARGET xplat_sdl3 PROPERTY INTERFACE_LINK_LIBRARIES m ${CMAKE_DL_LIBS} Threads::Threads)
    endif()
    add_library(xplat::sdl3 ALIAS xplat_sdl3)
    message(STATUS "SDL3: ${library}")
endfunction()

# xplat::sdl3 from the CMake package the SDK installs beside its own (<install>/lib/cmake/SDL3 and .../rexglue).
function(_xplat_sdl3_from_sdk prefix package_dir)
    if(NOT EXISTS "${package_dir}/SDL3Config.cmake")
        _xplat_sdl3_stop(${prefix} "There is no SDL3Config.cmake in '${package_dir}' (SDL3_DIR).")
    endif()
    if(NOT EXISTS "${package_dir}/../rexglue/rexglueConfig.cmake")
        _xplat_sdl3_stop(${prefix} "The SDL3 in '${package_dir}' (SDL3_DIR) isn't the ReXGlue SDK's.")
    endif()
    find_package(SDL3 CONFIG REQUIRED NO_DEFAULT_PATH PATHS "${package_dir}")
    if(NOT TARGET SDL3::SDL3-static)
        _xplat_sdl3_stop(${prefix} "The SDL3 in '${package_dir}' (SDL3_DIR) has no static library.")
    endif()
    add_library(xplat_sdl3 INTERFACE)
    target_link_libraries(xplat_sdl3 INTERFACE SDL3::SDL3-static)
    add_library(xplat::sdl3 ALIAS xplat_sdl3)
    message(STATUS "SDL3: the ReXGlue SDK's (${package_dir})")
endfunction()

# Defines xplat::sdl3, or stops configuring. `prefix` begins the names of the game's own options.
function(xplat_find_sdl3 prefix)
    set(${prefix}_SDL3_INCLUDE_DIR "" CACHE PATH "SDL3's include folder (the one holding SDL3/SDL.h)")
    set(${prefix}_SDL3_LIBRARY "" CACHE FILEPATH "SDL3's static library (libSDL3.a)")
    if(${prefix}_SDL3_INCLUDE_DIR OR ${prefix}_SDL3_LIBRARY)
        _xplat_sdl3_from_library(${prefix} "${${prefix}_SDL3_INCLUDE_DIR}" "${${prefix}_SDL3_LIBRARY}")
    elseif(SDL3_DIR)
        _xplat_sdl3_from_sdk(${prefix} "${SDL3_DIR}")
    else()
        _xplat_sdl3_stop(${prefix} "No SDL3 was given to this build.")
    endif()
endfunction()
