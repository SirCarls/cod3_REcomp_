# codclassic - Call of Duty Classic (Xbox Live Arcade, 2009; Call of Duty 1's engine) recompiled
# for PC on the ReXGlue SDK, the same SDK Call of Duty 3 uses (../recomp/). It is the base for
# United Offensive on the SDK: UO's PC files load on top of it and what UO added is written in C++
# beside it (dev/agents/acct2-uo/PLAN.md). [acct2-uo]
#
# SDK boilerplate lives in generated/rexglue.cmake (written by `rexglue init`; never edited by
# hand). The translated game goes to generated/default/ when the codclassic_codegen target runs
# (it is not part of the template).
#
# Graphics: the SDK's Xenos GPU emulation (librexgpu-xenos), Vulkan on Linux, Direct3D 12 and
# Vulkan on Windows (src/codclassic_app.cpp picks one).

cmake_minimum_required(VERSION 3.25)
project(codclassic LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(generated/rexglue.cmake)

# A cross build (the Windows .exe made on Linux) can't run the SDK's own rexglue.exe for the
# codegen, so it names the build machine's rexglue here, as Call of Duty 3's build does. The
# generated C++ is the same either way.
set(REXGLUE_CODEGEN "" CACHE FILEPATH "rexglue that runs the codegen (default: the SDK's)")
if(REXGLUE_CODEGEN)
    set_target_properties(rex::rexglue PROPERTIES
        IMPORTED_LOCATION "${REXGLUE_CODEGEN}"
        IMPORTED_LOCATION_RELEASE "${REXGLUE_CODEGEN}")
endif()

# [f2-function] 2026-12-08 Call of Duty 3's recomp/src: the shared F2 window (f2/) is built from its own folder.
set(COD3_RECOMP_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../recomp/src" CACHE PATH "Call of Duty 3's recomp/src (f2/)")

set(CODCLASSIC_SOURCES
    src/main.cpp
    src/codclassic_app.cpp
    src/game/audio_fpu.cpp  # the audio callback's floating-point state (acct2-cod2's SIGFPE)
    src/game/diagnostics.cpp  # the game's errors (Com_Error) in the port's log
    src/game/film_log.cpp  # a log line per film: its speed against its own frame rate (step 6)
    src/game/frame_rate.cpp  # the frame limit (codclassic_max_fps) before each Com_Frame
    src/game/codclassic_mouse.cpp  # [bo1-mouse] 2026-12-08 the game's own PC mouse look (raw counts, any frame rate)
    src/game/port_defaults.cpp  # the keyboard pad and the guest vblank rate (SDK settings' defaults)
    src/game/test_start.cpp  # tests: a console command after the first frames (codclassic_debug_start_*)
    src/game/test_pad.cpp  # tests: controller buttons at set times (codclassic_debug_pad)
    src/game/test_watch.cpp  # tests: who writes a guest word (codclassic_debug_watch)
    src/game/test_track.cpp  # tests: the player's position each frame (codclassic_debug_track)
    src/game/native_census.cpp  # native renderer step 1: back-end census (codclassic_debug_census)
    src/game/x360shared_imports.cpp  # the x360shared.xdl imports: to the module once loaded (PLAN 2c)
    # [f2-function] 2026-12-08 the F2 settings window shared by every game's port (../recomp/src/f2/), built from its
    # own folder, the same list as Black Ops'.
    src/codclassic_f2.cpp
    ${COD3_RECOMP_SRC}/f2/f2_common.cpp
    ${COD3_RECOMP_SRC}/f2/f2_accel.cpp
    ${COD3_RECOMP_SRC}/f2/f2_crosshair_cs2.cpp
    ${COD3_RECOMP_SRC}/f2/crosshair_cs2_code.cpp
    ${COD3_RECOMP_SRC}/f2/f2_render_size.cpp
    ${COD3_RECOMP_SRC}/f2/f2_console.cpp
    ${COD3_RECOMP_SRC}/ui/problem_log.cpp  # CONSOLE > Problems (an SDK log sink; f2_console.cpp)
    ${COD3_RECOMP_SRC}/f2/f2_screenshot.cpp  # CONSOLE > Logs > Take a screenshot
    ${COD3_RECOMP_SRC}/f2/f2_pad.cpp
    ${COD3_RECOMP_SRC}/f2/f2_rows.cpp
    ${COD3_RECOMP_SRC}/f2/f2_theme.cpp
    ${COD3_RECOMP_SRC}/f2/f2_window.cpp
    # [x360-native-gpu-mem] Shared Xbox 360 native GPU commands & Xenos decoders (../recomp/src/x360_native/gpu/).
    ${COD3_RECOMP_SRC}/x360_native/gpu/d3d_no_hardware.cpp
    ${COD3_RECOMP_SRC}/x360_native/gpu/d3d_gamma.cpp
    ${COD3_RECOMP_SRC}/x360_native/gpu/d3d_queries.cpp
    ${COD3_RECOMP_SRC}/x360_native/gpu/d3d_skip_draws.cpp
    ${COD3_RECOMP_SRC}/x360_native/gpu/xenos_texture.cpp
    ${COD3_RECOMP_SRC}/x360_native/gpu/xenos_vertex.cpp
    ${COD3_RECOMP_SRC}/x360_native/mem/native_arena64.cpp
    ${COD3_RECOMP_SRC}/x360_native/mem/handle_table64.cpp
)

if(WIN32)
    add_executable(codclassic WIN32 ${CODCLASSIC_SOURCES})
else()
    add_executable(codclassic ${CODCLASSIC_SOURCES})
endif()

target_include_directories(codclassic PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${COD3_RECOMP_SRC})

# GPU_PLUGINS stages librexgpu-xenos next to the program; it is loaded at start
# (CodClassicApp::OnPreSetup).
rexglue_setup_target(codclassic GPU_PLUGINS xenos)

# [f2-function] 2026-12-08 inputkit (the project's inputkit/ folder, the input code every game shares), which the
# shared F2 window's sensitivity scales use (recomp/src/f2/f2_accel.cpp: inputkit/sens_scale.h), found as Black Ops'
# project finds it: INPUTKIT_DIR when given; otherwise next to COD3_RECOMP_SRC's COD_3_WAW_Setup-tool/, or 2 up from
# this folder (a build in place).
if(NOT INPUTKIT_DIR)
    foreach(_ik IN ITEMS "${COD3_RECOMP_SRC}/../../../inputkit" "${CMAKE_CURRENT_SOURCE_DIR}/../../inputkit")
        if(NOT INPUTKIT_DIR AND EXISTS "${_ik}/cmake/Inputkit.cmake")
            get_filename_component(INPUTKIT_DIR "${_ik}" ABSOLUTE)
        endif()
    endforeach()
endif()
if(NOT EXISTS "${INPUTKIT_DIR}/cmake/Inputkit.cmake")
    message(FATAL_ERROR "codclassic: the project's inputkit/ folder wasn't found (INPUTKIT_DIR, next to "
        "COD3_RECOMP_SRC's tool folder, or 2 up). Configure with -DINPUTKIT_DIR=<project>/inputkit.")
endif()
include("${INPUTKIT_DIR}/cmake/Inputkit.cmake")
inputkit_add_library()
# [pkg-1215] 2026-12-15 xplat's headers (the project's xplat/, next to inputkit/): xplat/game_title.h, the window
# title every game shares
get_filename_component(_xplat_include "${INPUTKIT_DIR}/../xplat/include" ABSOLUTE)
if(NOT EXISTS "${_xplat_include}/xplat/game_title.h")
    message(FATAL_ERROR "codclassic: the project's xplat/ folder wasn't found next to inputkit/ (${_xplat_include}).")
endif()
target_include_directories(codclassic PRIVATE "${_xplat_include}")

# MinGW: the SDK's entry point is wWinMain, which MinGW's C runtime calls only when the program
# links with -municode.
if(MINGW)
    target_link_options(codclassic PRIVATE -municode)
endif()

# [bo1-mouse] 2026-12-08 the mouse look uses inputkit too (the motion queue and the pointer hold).
target_link_libraries(codclassic PRIVATE inputkit::inputkit)

# Linux: the SDK links librexruntime.so with an $ORIGIN rpath but doesn't put it next to the
# program, so copy it there.
if(UNIX AND NOT APPLE)
    add_custom_command(TARGET codclassic POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:rex::runtime> $<TARGET_FILE_DIR:codclassic>
        VERBATIM)
endif()

# The package's code modules: generated/rexglue.cmake makes a shared library for each [[modules]] entry
# (codclassic_x360shared, codclassic_cgame_sp, ...), and the SDK loads one by that bare name when the game
# loads the module. MinGW names a shared library lib<target>.dll, but LoadLibrary adds only ".dll", so on
# Windows the module DLLs get no prefix (as on Linux, where the SDK's patch 0003 tries lib<name>.so).
if(WIN32)
    foreach(module x360shared cgame_sp game_sp ui_sp)
        if(TARGET codclassic_${module})
            set_target_properties(codclassic_${module} PROPERTIES PREFIX "")
        endif()
    endforeach()
endif()

# cgame_sp and ui_sp import from x360shared.xdl too. Their thunks are undefined symbols in each library
# (dlopen refuses it, run acct2-uo-r10), so the forwarders' file goes into each, with the module's list
# (CODCLASSIC_MODULE_<NAME>), compiled without the module's precompiled header of generated code.
set_source_files_properties(src/game/x360shared_imports.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
foreach(module cgame_sp ui_sp)
    if(TARGET codclassic_${module})
        string(TOUPPER ${module} module_upper)
        target_sources(codclassic_${module} PRIVATE src/game/x360shared_imports.cpp)
        target_compile_definitions(codclassic_${module} PRIVATE CODCLASSIC_MODULE_${module_upper}=1)
    endif()
endforeach()

# codclassicmp, the multiplayer program (cod_mp.xex), built next to codclassic from mp/ (its own
# codegen glue), last, as Call of Duty 3's cod3mp is. Left out when the multiplayer program isn't
# in assets/.
option(CODCLASSIC_BUILD_MP "Build codclassicmp, the multiplayer program (cod_mp.xex)" ON)
if(CODCLASSIC_BUILD_MP AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/cod_mp.xex")
    add_subdirectory(mp)
endif()
