# Big Red One port: the build.
#
#   cmake -S bro -B bro/out -DXBOXRECOMP_DIR=<xboxrecomp checkout> -DBRO_GEN_DIR=<recompiler output> \
#         -DSDL3_DIR=<work folder>/rexglue-sdk/out/install/linux-amd64/lib/cmake/SDL3
#   cmake --build bro/out -j
#
# XBOXRECOMP_DIR: a checkout of xboxrecomp (its kernel replacement, platform, USB and input libraries are used;
#   its GPU, audio-chip, Direct3D and movie libraries are not).
# BRO_GEN_DIR: the folder the recompiler wrote the game's C into (its --gen-dir), default bro/generated.
#   The generated C is the game's code, so it stays on each user's machine (git-ignored).
cmake_minimum_required(VERSION 3.20)
project(bro C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(XBOXRECOMP_DIR "" CACHE PATH "xboxrecomp checkout")
set(BRO_GEN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/generated" CACHE PATH "The recompiler's --gen-dir output")
# [acct2-bro-game] How hard the compiler works on the generated C (the game's own code), as compiler flags with
# spaces between them. -O1 compiles fastest. "-O2 -fno-strict-aliasing" ran the game's frame in about half the time
# in Gela (2026-11-07: 2.8 -> 1.5 ms) at about twice the build time; the generated code reads and writes the same
# memory as different types (an int's bits as a float), so it is never compiled with strict aliasing.
set(BRO_GEN_OPTIMIZE "-O1" CACHE STRING "Compiler flags for the generated C, e.g. -O1 or \"-O2 -fno-strict-aliasing\"")
separate_arguments(BRO_GEN_OPTIMIZE_LIST UNIX_COMMAND "${BRO_GEN_OPTIMIZE}")
get_filename_component(BRO_REPO_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

if(NOT EXISTS "${XBOXRECOMP_DIR}/src/kernel/kernel.h")
    message(FATAL_ERROR "Set XBOXRECOMP_DIR to an xboxrecomp checkout (src/kernel/kernel.h not found in '${XBOXRECOMP_DIR}')")
endif()
if(NOT EXISTS "${BRO_GEN_DIR}")
    message(FATAL_ERROR "BRO_GEN_DIR '${BRO_GEN_DIR}' does not exist: run the recompiler first (bro/README.md)")
endif()
find_package(Python3 REQUIRED COMPONENTS Interpreter)

add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX)
# [bro1-native1] 2026-12-15 BRO_MP: the multiplayer program (codmp_xboxf.xbe), from the sources and tables
# tools/bro_decomp/mkmp.sh translates (mp_translate.py); the parts that only the campaign has are left out
option(BRO_MP "Build the multiplayer program (translated sources and its own recompiled C)" OFF)
if(BRO_MP)
    add_compile_definitions(BRO_MP=1)
endif()
set(XR "${XBOXRECOMP_DIR}/src")

# xboxrecomp's host libraries, as it builds them
add_subdirectory("${XR}/platform" "${CMAKE_BINARY_DIR}/xboxrecomp/platform")
add_subdirectory("${XR}/input" "${CMAKE_BINARY_DIR}/xboxrecomp/input")
add_subdirectory("${XR}/usb" "${CMAKE_BINARY_DIR}/xboxrecomp/usb")

# xboxrecomp's kernel replacement, without its GPU command-stream player (nv2a_pb_scan.c, nv2a_pb_exec.c,
# nv2a_vsh_interp.c, nv2a_combiner.c): nothing here emulates the GPU. src/runtime/no_gpu_emulation.c stands in
# for the few of their functions the kernel calls.
set(BRO_KERNEL_SOURCES
    kernel_path.c kernel_pool.c kernel_rtl.c kernel_memory.c kernel_file.c kernel_missing.c kernel_thread.c
    kernel_sync.c kernel_hal.c kernel_guest_cpu.c kernel_xbox.c kernel_ob.c kernel_io.c kernel_crypto.c
    kernel_thunks.c kernel_bridge.c xbox_memory_layout.c guest_vmem.c icall_feedback.c recomp_trace.c
    nv2a_flip_hold.c)
list(TRANSFORM BRO_KERNEL_SOURCES PREPEND "${XR}/kernel/")
add_library(xbox_kernel STATIC ${BRO_KERNEL_SOURCES} src/runtime/no_gpu_emulation.c
            "${CMAKE_CURRENT_SOURCE_DIR}/../xplat/src/xnative_sync.c")   # [bro1-native1] WS1 sync layer
target_include_directories(xbox_kernel PUBLIC "${XR}/kernel" "${XR}" "${XBOXRECOMP_DIR}/templates/runtime")
# [waw-decomp/bro1-native1] 2026-12-01 the kernel layer answers from the host directly through xplat's headers
# (xplat/xnative_clock.h); Finest Hour's CMake adds the same line
target_include_directories(xbox_kernel PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../xplat/include")
if(WIN32)
    target_link_libraries(xbox_kernel PUBLIC platform kernel32 bcrypt)
else()
    find_package(OpenSSL REQUIRED)
    target_link_libraries(xbox_kernel PUBLIC platform OpenSSL::Crypto)
endif()
target_link_libraries(xbox_kernel PRIVATE xbox_usb)
if(MSVC)
    target_compile_options(xbox_kernel PRIVATE /O2 /GS- /Gy)
    target_compile_definitions(xbox_kernel PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(xbox_kernel PRIVATE -O2 -Wno-unused-parameter)
endif()

# The stand-ins, generated from the committed table
set(BRO_STAND_INS_C "${CMAKE_BINARY_DIR}/stand_ins.c")
add_custom_command(
    OUTPUT "${BRO_STAND_INS_C}" "${CMAKE_BINARY_DIR}/ngl_stand_ins_ids.h"
    COMMAND Python3::Interpreter "${BRO_REPO_DIR}/tools/bro_decomp/ngl_stubs.py"
            --from-table "${CMAKE_CURRENT_SOURCE_DIR}/config/stand_in_functions.tsv" "${BRO_STAND_INS_C}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/config/stand_in_functions.tsv" "${BRO_REPO_DIR}/tools/bro_decomp/ngl_stubs.py"
    COMMENT "Generating the NGL, Direct3D and DirectSound stand-ins")

# The game's recompiled code
file(GLOB BRO_GEN_SOURCES CONFIGURE_DEPENDS "${BRO_GEN_DIR}/*.c")

add_executable(bro
    src/main.c
    src/recomp_manual.c
    src/runtime/bro_fast_sincos.c       # [acct2-bro] the game's fast sine and cosine (0x000110F0), natively
    src/runtime/bro_physics_step.c      # [waw-decomp/bro1] the game's physics in fixed steps (0x00233BD0)
    src/runtime/bro_server_step.c       # [waw-decomp/bro1] the game's update in fixed steps (0x002F2E40)
    src/runtime/bro_relaunch.c          # [acct2-bro] 2026-11-28 the game's reboot: the program starts again
    src/runtime/bro_chop_wrappers.c     # [waw-decomp/bro1] chop rounding where the game needs it; Sys_Milliseconds
    src/runtime/bro_sys_time.c          # [waw-decomp/bro1] 2026-12-01 the game's clock, exact (jitter)
    src/runtime/bro_disc_program.c      # [portable-1221] 2026-12-22 is the game folder from the disc this was made from?
    src/runtime/bro_path.c              # UTF-8 paths; one-step replace [waw-decomp/bro1] 2026-12-07
    src/runtime/bro_xapi_files.c        # [bro1-native1] WS1: XAPI files and saves, natively
    src/runtime/bro_no_online.c         # [bro1-native1] WS4: no USB stack, no network, natively
    src/runtime/bro_file_io_immediate.c # [bro1-native1] item M: read completions run when issued
    src/runtime/bro_turret_view.c       # [bro1-native1] a mounted gun drawn per frame (BRO_TURRET_VIEW)
    src/runtime/bro_push_apart.c        # [bro1-native1] out of a character sideways only (G_PushAwayFromEntities)
    src/runtime/bro_pm_capsule_push.c   # [bro1-native1] standing still never creeps (G_PushCapsuleOutOfSolids)
    src/runtime/bro_player_held.c       # [bro1-native1] a player stuck beside a squadmate gets free at any frame rate
    src/runtime/bro_script_globals.c     # [bro1-native1] the level scripts' globals outside the 32-bit memory
    src/runtime/bro_log.c                # [bro1-native1] the log's own thread, when it goes to a file
    src/runtime/bro_native_data.c        # [bro1-native1] the game's plain variables outside the 32-bit memory
    src/runtime/bro_fx_mesh.c           # [bro1-native1] B1: the effects' models (FxOp31) drawn natively
    src/settings/bro_video_mode.c       # [bro1-native1] WS4: video settings from the port's display settings
    src/settings/bro_language.c         # [waw-decomp/bro1] game.language: the language on a disc with several
    src/settings/bro_tweaks.c           # [waw-decomp/bro1] aim assist off, skip intro, sprint seconds
    src/ngl/bro_screenshot.c            # [waw-decomp/bro1] screenshots (F2's row, nglSaveScreenshot)
    src/ngl/ngl_log.c
    src/ngl/ngl_frame_clock.c
    src/ngl/ngl_movie.c
    src/ngl/ngl_fps_counter.c
    src/settings/bro_settings.c
    src/settings/bro_view.c
    src/settings/bro_game_cvars.c       # [f2-menus] the game's own cvars, for the F2 window
    src/settings/bro_game_options.c     # [menus-native] 2026-11-30 the game's own Options page's settings
    src/ngl/ngl_scene.c
    src/ngl/ngl_font.c
    src/ngl/ngl_texture.c
    src/ngl/ngl_present.c
    src/ngl/ngl_quad.c
    src/ngl/ngl_screen_item.c
    src/ngl/ngl_texture_load.c
    src/ngl/ngl_mesh.c
    src/ngl/ngl_quad_batch.c
    src/input/bro_pad.c
    src/input/bro_rumble.c              # [bro1-native1] the pad's motors (XInputSetState -> SDL_RumbleGamepad)
    src/input/bro_binds.c
    src/input/bro_menu_mouse.c          # [waw-decomp/bro1] the mouse in the game's menus (input.menu_mouse)
    src/input/bro_key_prompts.c         # [waw-decomp/bro1] 2026-12-01 prompts show the keys (input.key_prompts)
    src/audio/bro_media.c
    src/audio/bro_sound.c
    src/script/bro_script_threads.c
    src/debug/bro_debug.c
    "${BRO_STAND_INS_C}"
    ${BRO_GEN_SOURCES})
if(BRO_MP)
    set_target_properties(bro PROPERTIES OUTPUT_NAME bromp)     # next to bro: bro_relaunch.c's other_program
    # the game's network over the project's shared UDP layer (xplat/xnet_udp.h), with libsodium built from source
    target_sources(bro PRIVATE src/runtime/bro_xnet.c src/debug/bro_mp_trace.c src/runtime/bro_mp_messages.c
        src/runtime/bro_mp_peer.c src/runtime/bro_mp_level_pump.c
        "${CMAKE_CURRENT_SOURCE_DIR}/../xplat/src/xnet_udp.c" "${CMAKE_CURRENT_SOURCE_DIR}/../xplat/src/xnet_udp_lan.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/../xplat/src/xnet_udp_crypto.c")
    include("${CMAKE_CURRENT_SOURCE_DIR}/../xplat/cmake/Libsodium.cmake")
    target_link_libraries(bro PRIVATE xplat::sodium)
    if(WIN32)
        target_link_libraries(bro PRIVATE ws2_32)
    endif()
endif()
target_include_directories(bro PRIVATE src/ngl src/input src/audio src/script src/debug src/settings src/runtime "${CMAKE_BINARY_DIR}" "${BRO_GEN_DIR}" "${XBOXRECOMP_DIR}/include")
# [waw-decomp/bro1-native1] 2026-12-01 xplat (next to bro/), the project's shared platform layer: header-only pieces
# Big Red One and Finest Hour share, first xplat/rz_float.h (exact chop float math, no rounding-mode switch)
target_include_directories(bro PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../xplat/include")
if(UNIX AND NOT APPLE)
    # the kernel and the USB/input libraries call each other; GNU ld needs them in one group
    target_link_libraries(bro PRIVATE -Wl,--start-group xbox_kernel xbox_usb xbox_input platform -Wl,--end-group)
else()
    target_link_libraries(bro PRIVATE xbox_kernel xbox_usb xbox_input platform)
endif()
# The window, the sound output and the pads through SDL3 (src/ngl/ngl_present.c, src/audio/bro_sound.c,
# src/input/bro_pad.c): always the static SDL3 of CoD3's SDK, named by SDL3_DIR or by BRO_SDL3_INCLUDE_DIR and
# BRO_SDL3_LIBRARY. Without it the build stops here (xplat/cmake/XplatSdl3.cmake has the reasons).
include("${BRO_REPO_DIR}/xplat/cmake/XplatSdl3.cmake")
xplat_find_sdl3(BRO)
target_link_libraries(bro PRIVATE xplat::sdl3)
target_compile_definitions(bro PRIVATE BRO_HAVE_SDL3=1)
if(NOT WIN32)
    # xboxrecomp's input library links SDL2 for a keyboard path this port doesn't use (bro_pad.c reads the keyboard
    # through SDL3), so only one SDL ends up in the program
    get_target_property(_bro_input_links xbox_input INTERFACE_LINK_LIBRARIES)
    list(REMOVE_ITEM _bro_input_links SDL2::SDL2)
    set_target_properties(xbox_input PROPERTIES INTERFACE_LINK_LIBRARIES "${_bro_input_links}")
endif()
if(UNIX)
    target_link_libraries(bro PRIVATE m)
endif()
# [input-port] 2026-11-24: inputkit (the project's inputkit/ folder, the input code every game shares: the key names
# and bind rules of src/input/bro_binds.c, the sticks' dead zone in bro_pad.c), next to bro/ unless INPUTKIT_DIR names
# it. It is C++ inside with a C interface, so the program links as C++.
enable_language(CXX)
if(NOT INPUTKIT_DIR)
    get_filename_component(INPUTKIT_DIR "${BRO_REPO_DIR}/inputkit" ABSOLUTE)
endif()
if(NOT EXISTS "${INPUTKIT_DIR}/cmake/Inputkit.cmake")
    message(FATAL_ERROR "bro: the project's inputkit/ folder wasn't found (INPUTKIT_DIR, or next to bro/). "
        "Configure with -DINPUTKIT_DIR=<project>/inputkit.")
endif()
include("${INPUTKIT_DIR}/cmake/Inputkit.cmake")
inputkit_add_library()
inputkit_link_c(bro)
# [waw-decomp/bro1] 2026-12-01 glyphkit (the project's glyphkit/ folder: the button glyphs every game shares), optional:
# next to bro/ unless GLYPHKIT_DIR names it. Found: built in, with BRO_HAVE_GLYPHKIT (input.glyphkit, off by default,
# draws the prompts with it: src/ngl/ngl_font.c). Missing: nothing changes, the tree builds as before.
if(NOT GLYPHKIT_DIR)
    get_filename_component(_bro_glyphkit_dir "${BRO_REPO_DIR}/glyphkit" ABSOLUTE)
else()
    set(_bro_glyphkit_dir "${GLYPHKIT_DIR}")
endif()
if(EXISTS "${_bro_glyphkit_dir}/cmake/Glyphkit.cmake")
    include("${_bro_glyphkit_dir}/cmake/Glyphkit.cmake")
    glyphkit_add_library()
    glyphkit_link_c(bro)
    target_compile_definitions(bro PRIVATE BRO_HAVE_GLYPHKIT=1)
    message(STATUS "glyphkit: on (${_bro_glyphkit_dir}; input.glyphkit turns it on in the game)")
else()
    message(STATUS "glyphkit: left out (no glyphkit/ next to bro/, and GLYPHKIT_DIR not given)")
endif()
unset(_bro_glyphkit_dir)
find_package(Threads REQUIRED)
# dladdr and a timer thread, for src/debug/bro_debug.c's crash and where-is-it reports
target_link_libraries(bro PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
# [waw-decomp/bro1-native1] 2026-12-07 the native file layer (bro_xapi_files.c) calls xplat's functions (paths, stat,
# directories): link the project's shared xplat library, built from ../xplat beside bro/ (both systems)
if(NOT TARGET xplat)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../xplat" "${CMAKE_BINARY_DIR}/xplat")
endif()
target_link_libraries(bro PRIVATE xplat::xplat)
if(WIN32)
    # [waw-decomp/bro1] 2026-11-24 main.c asks for 1 ms timer resolution (timeBeginPeriod), which is in winmm
    target_link_libraries(bro PRIVATE winmm)
endif()
# NGL on Vulkan (../ngl_vk), when the Vulkan headers, loader and glslc are there; without it frames are not drawn
find_package(Vulkan)
include("${BRO_REPO_DIR}/xplat/cmake/XplatNglVk.cmake")
xplat_find_port_glslc(BRO)
if(Vulkan_FOUND AND BRO_GLSLC)
    add_subdirectory("${BRO_REPO_DIR}/ngl_vk" "${CMAKE_BINARY_DIR}/ngl_vk")
    target_link_libraries(bro PRIVATE ngl_vk)
    target_compile_definitions(bro PRIVATE BRO_HAVE_VULKAN=1)
    # [acct2-ocr] 2026-11-12 (written by acct2-bro): on Windows src/ngl/ngl_present.c makes the window's Vulkan
    # surface itself (vkCreateWin32SurfaceKHR), so the program links the loader there; ngl_vk no longer passes it
    # on (11-09)
    if(WIN32 AND TARGET Vulkan::Vulkan)                    # [acct2-ocr]
        target_link_libraries(bro PRIVATE Vulkan::Vulkan)  # [acct2-ocr]
        # [missing-deps] a PC without a graphics driver gets the game's own message, not Windows'
        xplat_load_vulkan_on_first_call(bro)
    endif()                                                # [acct2-ocr]
else()
    message(WARNING "Vulkan or a shader compiler (glslc or glslang) not found: building without ngl_vk, so frames are not drawn")
endif()

# [f2-menus] The F2 settings window (src/f2/, dev/agents/f2-menus/bro/BRO-F2.md): Call of Duty 3's window, shared with
# the other games' ports (BRO_F2_SHARED_DIR: COD_3_WAW_Setup-tool/recomp/src), drawn with Dear ImGui (BRO_IMGUI_DIR:
# the rexglue SDK's thirdparty/imgui) over ngl_vk's picture. Left out without ngl_vk, a C++ compiler or those two
# folders.
set(BRO_IMGUI_DIR "" CACHE PATH "Dear ImGui (the rexglue SDK's thirdparty/imgui), for the F2 window")
set(BRO_F2_SHARED_DIR "${BRO_REPO_DIR}/COD_3_WAW_Setup-tool/recomp/src" CACHE PATH "The shared F2 window's f2/ and ui/")
# BRO_IMGUI_DIR not given: Call of Duty 3's SDK, when the SDL3 in use is the one it built (the setup tool passes
# SDL3_DIR = <work>/rexglue-sdk/out/install/<preset>/lib/cmake/SDL3; Dear ImGui is <work>/rexglue-sdk/thirdparty/imgui).
# Linux only until a Windows build of the window has been tried.
if(NOT BRO_IMGUI_DIR AND SDL3_DIR AND NOT WIN32)
    get_filename_component(_bro_f2_sdk "${SDL3_DIR}/../../../../../.." ABSOLUTE)
    if(EXISTS "${_bro_f2_sdk}/thirdparty/imgui/imgui.h")
        set(BRO_IMGUI_DIR "${_bro_f2_sdk}/thirdparty/imgui")
    endif()
endif()
include(CheckLanguage)
check_language(CXX)
if(TARGET ngl_vk AND CMAKE_CXX_COMPILER
   AND EXISTS "${BRO_IMGUI_DIR}/imgui.h" AND EXISTS "${BRO_IMGUI_DIR}/backends/imgui_impl_vulkan.cpp"
   AND EXISTS "${BRO_F2_SHARED_DIR}/f2/f2_rows.cpp" AND EXISTS "${BRO_F2_SHARED_DIR}/menukit/menukit_nav.cpp")
    enable_language(CXX)
    add_library(bro_f2 STATIC
        src/f2/bro_f2.cpp src/f2/bro_f2_store.cpp src/f2/bro_dvars.cpp
        "${BRO_F2_SHARED_DIR}/f2/f2_rows.cpp" "${BRO_F2_SHARED_DIR}/f2/f2_theme.cpp"
        "${BRO_F2_SHARED_DIR}/f2/f2_pad.cpp" "${BRO_F2_SHARED_DIR}/f2/f2_console.cpp"
        "${BRO_F2_SHARED_DIR}/f2/f2_accel.cpp"   # [f2-menus] 2026-11-11 in-game mouse acceleration, randomizer, scales
        # [waw-decomp/bro1] 2026-12-07 add23: the shared crosshair (the CROSSHAIR page) and BRO's hooks for it
        src/f2/bro_xhair.cpp "${BRO_F2_SHARED_DIR}/f2/f2_crosshair_cs2.cpp"     # [waw-decomp/bro1] 2026-12-07
        "${BRO_F2_SHARED_DIR}/f2/crosshair_cs2_code.cpp"                        # [waw-decomp/bro1] 2026-12-07
        # [menus-native] 2026-11-30 the native in-game Options (src/menus/bro_menus.h), Finest Hour's, on
        # menukit (the core every port shares: BRO_F2_SHARED_DIR/menukit)
        src/menus/bro_menus.cpp src/menus/bro_menus_draw.cpp
        "${BRO_F2_SHARED_DIR}/menukit/menukit_data.cpp" "${BRO_F2_SHARED_DIR}/menukit/menukit_nav.cpp"
        "${BRO_IMGUI_DIR}/imgui.cpp" "${BRO_IMGUI_DIR}/imgui_draw.cpp" "${BRO_IMGUI_DIR}/imgui_tables.cpp"
        "${BRO_IMGUI_DIR}/imgui_widgets.cpp" "${BRO_IMGUI_DIR}/backends/imgui_impl_sdl3.cpp"
        "${BRO_IMGUI_DIR}/backends/imgui_impl_vulkan.cpp")
    set_target_properties(bro_f2 PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
    # ngl_vk opens the Vulkan loader at run time, so nothing links to it: ImGui's backend looks its functions up too
    target_compile_definitions(bro_f2 PRIVATE IMGUI_IMPL_VULKAN_NO_PROTOTYPES VK_NO_PROTOTYPES)
    target_include_directories(bro_f2 PRIVATE src/f2/shim src/f2 src/settings "${BRO_F2_SHARED_DIR}" "${BRO_IMGUI_DIR}"
                               "${BRO_IMGUI_DIR}/backends" "${BRO_REPO_DIR}/ngl_vk/include")
    target_link_libraries(bro_f2 PRIVATE xplat::sdl3 ngl_vk)
    target_compile_definitions(bro_f2 PRIVATE BRO_HAVE_SDL3=1)
    # [menus-native] 2026-11-30 the native Options' files (bro/menus/, made by
    # dev/agents/acct2-fh/menus/genmenus2.py), as Finest Hour's: built in (bro_menus_data.inc, for when the copies
    # beside the program are missing) and copied beside the program (menus/), which is read first, so a menu can be
    # changed without a build. src/ last: "menus/bro_menus.h" and "input/bro_menu_mouse.h" (bro_ui_paused).
    target_include_directories(bro_f2 PRIVATE src)
    set(_bro_menu_files "${CMAKE_CURRENT_SOURCE_DIR}/menus/bro/pause_options.toml"
        "${CMAKE_CURRENT_SOURCE_DIR}/menus/bro/settings.toml" "${CMAKE_CURRENT_SOURCE_DIR}/menus/common/text_en.toml")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_bro_menu_files})
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/menus/bro/pause_options.toml" BRO_MENU_PAUSE_OPTIONS)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/menus/bro/settings.toml" BRO_MENU_SETTINGS)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/menus/common/text_en.toml" BRO_MENU_TEXT)
    configure_file(src/menus/bro_menus_data.inc.in "${CMAKE_CURRENT_BINARY_DIR}/menus/bro_menus_data.inc" @ONLY)
    target_include_directories(bro_f2 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/menus")
    add_custom_command(TARGET bro POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/menus" "$<TARGET_FILE_DIR:bro>/menus")
    # [waw-decomp/bro1] 2026-11-25 the shared console without its Problems page (it needs the SDK's logging)
    target_compile_definitions(bro_f2 PRIVATE F2_NO_PROBLEM_LOG=1)
    target_link_libraries(bro PRIVATE bro_f2)
    # [waw-decomp/bro1] 2026-11-24 f2_accel.cpp (shared F2) includes inputkit/sens_scale.h: bro_f2 gets inputkit's
    # include path and library the same way bro does (inputkit_add_library() ran above, at line 165)
    target_link_libraries(bro_f2 PRIVATE inputkit::inputkit)
    target_include_directories(bro PRIVATE src/f2)
    target_compile_definitions(bro PRIVATE BRO_HAVE_F2=1)
    message(STATUS "F2 settings window: on (Dear ImGui from ${BRO_IMGUI_DIR})")
else()
    message(STATUS "F2 settings window: left out (needs ngl_vk, a C++ compiler, BRO_IMGUI_DIR and BRO_F2_SHARED_DIR)")
endif()
# Registers the lifted code can name that user code never really uses (src/x86_privileged.h)
set(BRO_PRIVILEGED_H "${CMAKE_CURRENT_SOURCE_DIR}/src/x86_privileged.h")
if(MSVC)
    target_compile_options(bro PRIVATE /bigobj)
    target_link_options(bro PRIVATE /LARGEADDRESSAWARE)
    set_source_files_properties(${BRO_GEN_SOURCES} PROPERTIES COMPILE_OPTIONS "/FI${BRO_PRIVILEGED_H}")
else()
    # the generated files are large and the lifted code is not written for warnings
    # [waw-decomp/bro1] 2026-11-25 -ffp-contract=off: the game's float steps rounded one by one (no fused
    # multiply-adds should a later -march allow them), the same on gcc and clang
    set_source_files_properties(${BRO_GEN_SOURCES} PROPERTIES COMPILE_OPTIONS
                                "-w;${BRO_GEN_OPTIMIZE_LIST};-ffp-contract=off;-include;${BRO_PRIVILEGED_H}")
endif()

# [acct2-bro] 2026-11-13: the game's fast sine and cosine rounds each step as the game's code does, so no fused
# multiply-adds there (MSVC makes none unless asked)
if(NOT MSVC)
    set_source_files_properties(src/runtime/bro_fast_sincos.c src/runtime/bro_chop_wrappers.c
                                PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")   # [bro1-native1] chop math too
endif()

# [waw-decomp] 2026-11-16 Everything the program links but the recompiled C, as one target: the setup tool
# (c3w/bro.py) builds it while the recompiler is still writing the C, on the processor cores the recompiler leaves
# idle. Not part of the default build.
add_custom_target(bro_libraries)
add_dependencies(bro_libraries xbox_kernel xbox_usb xbox_input platform)
if(TARGET ngl_vk)
    add_dependencies(bro_libraries ngl_vk)
endif()
if(TARGET bro_f2)
    add_dependencies(bro_libraries bro_f2)
endif()
