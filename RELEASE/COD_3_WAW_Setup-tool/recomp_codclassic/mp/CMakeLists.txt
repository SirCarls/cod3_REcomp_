# codclassicmp - Call of Duty Classic's multiplayer program (cod_mp.xex), the second ReXGlue target
# next to codclassic. [acct2-uo]
#
# Added by the top-level CMakeLists.txt (add_subdirectory), last: this folder's generated glue
# defines the SDK macros again for its own target. The program around the game is the campaign's
# (../src/codclassic_app.cpp), built with CODCLASSIC_MP for this program's names.

project(codclassicmp LANGUAGES C CXX)

# The campaign's generated source list and include folder come down from the parent folder's
# scope. Before this program's first codegen its own list doesn't exist yet, and the glue below
# would then claim the campaign's sources as its outputs too (ninja: "multiple rules generate";
# acct2-cod2 met this with cod2mp).
unset(REXGLUE_ENTRYPOINT_GENERATED_SOURCES)
unset(REXGLUE_ENTRYPOINT_INCLUDE_DIR)
unset(GENERATED_SOURCES)

# The multiplayer modules (codclassicmp_x360shared, codclassicmp_cgame_mp, ...) go next to their host
# program, the one the generated glue names in REXGLUE_HOST_TARGET. This folder would inherit the
# parent's value (codclassic), which put them beside the campaign program, where codclassicmp's own
# copy of the runtime ($ORIGIN) doesn't look for them.
set(REXGLUE_HOST_TARGET codclassicmp)

include(generated/rexglue.cmake)

set(CODCLASSIC_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../src)

set(CODCLASSICMP_SOURCES
    ${CODCLASSIC_SRC}/main_mp.cpp
    ${CODCLASSIC_SRC}/codclassic_app.cpp
    ${CODCLASSIC_SRC}/game/audio_fpu.cpp
    ${CODCLASSIC_SRC}/game/diagnostics.cpp
    ${CODCLASSIC_SRC}/game/film_log.cpp
    ${CODCLASSIC_SRC}/game/frame_rate.cpp
    ${CODCLASSIC_SRC}/game/codclassic_mouse.cpp  # [bo1-mouse] the game's own PC mouse look
    ${CODCLASSIC_SRC}/game/port_defaults.cpp
    ${CODCLASSIC_SRC}/game/test_start.cpp
    ${CODCLASSIC_SRC}/game/test_pad.cpp  # [codclassic] tests: controller buttons at set times
    ${CODCLASSIC_SRC}/game/test_watch.cpp  # [codclassic] tests: who writes a guest word
    ${CODCLASSIC_SRC}/game/test_track.cpp  # [codclassic] tests: the player's position each frame
    ${CODCLASSIC_SRC}/game/x360shared_imports.cpp  # the x360shared.xdl imports
    # [f2-function] 2026-12-08 the F2 settings window shared by every game's port (../recomp/src/f2/), built from its
    # own folder, the same list as Black Ops'.
    ${CODCLASSIC_SRC}/codclassic_f2.cpp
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
    # [x360-native-gpu-mem] Shared Xbox 360 native GPU commands & Xenos decoders (../../recomp/src/x360_native/gpu/).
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
    add_executable(codclassicmp WIN32 ${CODCLASSICMP_SOURCES})
else()
    add_executable(codclassicmp ${CODCLASSICMP_SOURCES})
endif()

target_include_directories(codclassicmp PRIVATE ${CODCLASSIC_SRC} ${COD3_RECOMP_SRC})
# [pkg-1215] 2026-12-15 xplat/game_title.h (the window's title): _xplat_include is set by the parent CMakeLists.txt
target_include_directories(codclassicmp PRIVATE "${_xplat_include}")
target_compile_definitions(codclassicmp PRIVATE CODCLASSIC_MP=1)

rexglue_setup_target(codclassicmp GPU_PLUGINS xenos)

if(MINGW)
    target_link_options(codclassicmp PRIVATE -municode)
endif()

# [bo1-mouse] 2026-12-08 inputkit: the parent CMakeLists.txt made the library (inputkit_add_library).
target_link_libraries(codclassicmp PRIVATE inputkit::inputkit)

# cgame_mp and ui_mp: the x360shared forwarders for their own thunks (see the parent CMakeLists.txt).
set_source_files_properties(${CODCLASSIC_SRC}/game/x360shared_imports.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
foreach(module cgame_mp ui_mp)
    if(TARGET codclassicmp_${module})
        string(TOUPPER ${module} module_upper)
        target_sources(codclassicmp_${module} PRIVATE ${CODCLASSIC_SRC}/game/x360shared_imports.cpp)
        target_compile_definitions(codclassicmp_${module} PRIVATE CODCLASSIC_MP=1 CODCLASSIC_MODULE_${module_upper}=1)
    endif()
endforeach()

# Windows: the module DLLs without MinGW's "lib" prefix (see the parent CMakeLists.txt).
if(WIN32)
    foreach(module x360shared cgame_mp game_mp ui_mp)
        if(TARGET codclassicmp_${module})
            set_target_properties(codclassicmp_${module} PROPERTIES PREFIX "")
        endif()
    endforeach()
endif()

if(UNIX AND NOT APPLE)
    add_custom_command(TARGET codclassicmp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:rex::runtime> $<TARGET_FILE_DIR:codclassicmp>
        VERBATIM)
endif()
