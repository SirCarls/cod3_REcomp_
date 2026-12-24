# NGL on Vulkan: the library both ports link. A game's own build adds it with add_subdirectory.
#
# Needs the Vulkan headers and glslc (it turns the shaders into SPIR-V when the library is built; nothing compiles
# shaders while a game runs).
# [rexglue-native] 2026-11-09: not the Vulkan loader: ngl_vk opens it when it starts (src/ngl_vk_functions.h), so the
# Windows build made on Linux, whose llvm-mingw has no Vulkan import library, builds it too. Code that calls Vulkan
# itself (ngl_vk_low.c) links the loader itself (Vulkan::Vulkan); it isn't passed on from here any more.
cmake_minimum_required(VERSION 3.20)
project(ngl_vk C CXX)

# [rexglue-native] 2026-11-09: the Vulkan headers' folder: NGL_VK_VULKAN_INCLUDE_DIR when the including build gives it
# (Call of Duty 3's does), else FindVulkan's as before (the system's), else, for a build for another system (Windows
# made on Linux), the first vulkan/vulkan.h in its CMAKE_PREFIX_PATH (the SDK's install), never the build PC's own.
if(NOT NGL_VK_VULKAN_INCLUDE_DIR)                                                         # [rexglue-native]
    if(CMAKE_CROSSCOMPILING)                                                              # [rexglue-native]
        find_path(NGL_VK_VULKAN_INCLUDE_DIR vulkan/vulkan.h NO_CMAKE_SYSTEM_PATH          # [rexglue-native]
                  NO_SYSTEM_ENVIRONMENT_PATH NO_CMAKE_ENVIRONMENT_PATH)                   # [rexglue-native]
    else()                                                                                # [rexglue-native]
        find_package(Vulkan QUIET)                                                        # [rexglue-native]
        set(NGL_VK_VULKAN_INCLUDE_DIR "${Vulkan_INCLUDE_DIR}")                            # [rexglue-native]
    endif()                                                                               # [rexglue-native]
endif()                                                                                   # [rexglue-native]
if(NOT NGL_VK_VULKAN_INCLUDE_DIR)                                                         # [rexglue-native]
    message(FATAL_ERROR "ngl_vk: the Vulkan headers (vulkan/vulkan.h) weren't found")      # [rexglue-native]
endif()                                                                                   # [rexglue-native]
find_program(NGL_VK_GLSLC NAMES glslc HINTS "${Vulkan_GLSLC_EXECUTABLE}" REQUIRED)

# Each shader becomes a C list of SPIR-V words that src/ngl_vk.cpp includes.
set(NGL_VK_SHADER_DIR "${CMAKE_CURRENT_BINARY_DIR}/shaders")
set(NGL_VK_SHADERS)
# [rexglue-native thread2 helper frontband-nets] 2026-12-01 fb1: what the shaders #include (the depth readers'
# one remap): every shader rule depends on it, so a change rebuilds them
set(NGL_VK_SHADER_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/shaders/depth_band.glsl"
                           "${CMAKE_CURRENT_SOURCE_DIR}/shaders/lamp_light.glsl")
foreach(shader quad.vert quad.frag quad2d.vert quad2d.frag mesh.vert mesh.frag grass.vert grass.frag
               shadow.frag dof_blur.frag dof_mix.frag tint.frag output.frag)
    set(spirv "${NGL_VK_SHADER_DIR}/${shader}.inc")
    add_custom_command(
        OUTPUT "${spirv}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${NGL_VK_SHADER_DIR}"
        COMMAND "${NGL_VK_GLSLC}" -mfmt=c -o "${spirv}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}" ${NGL_VK_SHADER_INCLUDES}
        COMMENT "Compiling ${shader} to SPIR-V")
    list(APPEND NGL_VK_SHADERS "${spirv}")
endforeach()
# The sea's shaders (ngl_vk/sea_water.h; src/scene/sea_water.cpp), and those of the shapes that it stays out of
# (ngl_vk/cut_outs.h; src/scene/cut_outs.cpp)
foreach(shader sea_sheet.vert sea_tile.vert sea_water.frag cut_out.vert cut_out.frag)
    set(spirv "${NGL_VK_SHADER_DIR}/${shader}.inc")
    add_custom_command(
        OUTPUT "${spirv}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${NGL_VK_SHADER_DIR}"
        COMMAND "${NGL_VK_GLSLC}" -mfmt=c -o "${spirv}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sea_water_draw.glsl"
        COMMENT "Compiling ${shader} to SPIR-V")
    list(APPEND NGL_VK_SHADERS "${spirv}")
endforeach()
# [rexglue-native] 2026-11-09: mesh.frag again without the uniforms' fabric (its descriptor sets 4 and 5), for a device
# that binds fewer than six sets (src/ngl_vk.cpp make_mesh_pipeline picks one)
set(NGL_VK_FOUR_SETS_SPIRV "${NGL_VK_SHADER_DIR}/mesh_four_sets.frag.inc")                  # [rexglue-native]
add_custom_command(                                                                         # [rexglue-native]
    OUTPUT "${NGL_VK_FOUR_SETS_SPIRV}"                                                      # [rexglue-native]
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${NGL_VK_SHADER_DIR}"                     # [rexglue-native]
    COMMAND "${NGL_VK_GLSLC}" -mfmt=c -DNGL_VK_FOUR_SETS -fshader-stage=frag                # [rexglue-native]
            -o "${NGL_VK_FOUR_SETS_SPIRV}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/mesh.frag"  # [rexglue-native]
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/mesh.frag" ${NGL_VK_SHADER_INCLUDES}  # [rexglue-native]
    COMMENT "Compiling mesh.frag without the fabric to SPIR-V")                             # [rexglue-native]
list(APPEND NGL_VK_SHADERS "${NGL_VK_FOUR_SETS_SPIRV}")                                     # [rexglue-native]
# [rexglue-native] 2026-11-10: the effect layer's two shaders (ngl_vk.h effect_layer; src/ngl_vk.cpp make_effect_layer)
# and the sky glow's three (ngl_vk.h ngl_vk_set_glow; src/ngl_vk.cpp make_glow)
foreach(shader effect_depth.frag effect_back.frag glow_first.frag glow_blur.frag glow_add.frag)  # [rexglue-native]
    set(spirv "${NGL_VK_SHADER_DIR}/${shader}.inc")                                         # [rexglue-native]
    add_custom_command(                                                                     # [rexglue-native]
        OUTPUT "${spirv}"                                                                   # [rexglue-native]
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${NGL_VK_SHADER_DIR}"                 # [rexglue-native]
        COMMAND "${NGL_VK_GLSLC}" -mfmt=c -o "${spirv}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}"  # [rexglue-native]
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}" ${NGL_VK_SHADER_INCLUDES}  # [rexglue-native]
        COMMENT "Compiling ${shader} to SPIR-V")                                            # [rexglue-native]
    list(APPEND NGL_VK_SHADERS "${spirv}")                                                  # [rexglue-native]
endforeach()                                                                                # [rexglue-native]
# [cod2-native] 2026-11-24: the IW bloom's two shaders (ngl_vk.h ngl_vk_set_bloom; src/ngl_vk.cpp make_bloom)
foreach(shader bloom_first.frag bloom_blur.frag sky_bleed.frag)                             # [cod2-native] g4
    set(spirv "${NGL_VK_SHADER_DIR}/${shader}.inc")                                         # [cod2-native]
    add_custom_command(                                                                     # [cod2-native]
        OUTPUT "${spirv}"                                                                   # [cod2-native]
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${NGL_VK_SHADER_DIR}"                 # [cod2-native]
        COMMAND "${NGL_VK_GLSLC}" -mfmt=c -o "${spirv}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}"  # [cod2-native]
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}" ${NGL_VK_SHADER_INCLUDES}  # [cod2-native]
        COMMENT "Compiling ${shader} to SPIR-V")                                            # [cod2-native]
    list(APPEND NGL_VK_SHADERS "${spirv}")                                                  # [cod2-native]
endforeach()                                                                                # [cod2-native]
# [rexglue-native-fx] 2026-11-11 fx1: the screen warp's two shaders (ngl_vk.h ngl_vk_set_screen_warp; src/ngl_vk.cpp make_heat)
foreach(shader heat_warp.vert heat_warp.frag)                                               # [rexglue-native-fx]
    set(spirv "${NGL_VK_SHADER_DIR}/${shader}.inc")                                         # [rexglue-native-fx]
    add_custom_command(                                                                     # [rexglue-native-fx]
        OUTPUT "${spirv}"                                                                   # [rexglue-native-fx]
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${NGL_VK_SHADER_DIR}"                 # [rexglue-native-fx]
        COMMAND "${NGL_VK_GLSLC}" -mfmt=c -o "${spirv}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}"  # [rexglue-native-fx]
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}" ${NGL_VK_SHADER_INCLUDES}  # [rexglue-native-fx]
        COMMENT "Compiling ${shader} to SPIR-V")                                            # [rexglue-native-fx]
    list(APPEND NGL_VK_SHADERS "${spirv}")                                                  # [rexglue-native-fx]
endforeach()                                                                                # [rexglue-native-fx]
# [acct2-fh] 2026-11-14 stage 5b: the window's sharpening and upscaling, AMD's FidelityFX CAS and FSR 1 (EASU, RCAS)
# (ngl_vk.h ngl_vk_set_window_sharpness; src/ngl_vk.cpp window_fx_record); Finest Hour's display.scaling "cas" and "fsr"
foreach(shader window_cas.frag window_easu.frag window_rcas.frag)                            # [acct2-fh]
    set(spirv "${NGL_VK_SHADER_DIR}/${shader}.inc")                                         # [acct2-fh]
    add_custom_command(                                                                     # [acct2-fh]
        OUTPUT "${spirv}"                                                                   # [acct2-fh]
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${NGL_VK_SHADER_DIR}"                 # [acct2-fh]
        COMMAND "${NGL_VK_GLSLC}" -mfmt=c -o "${spirv}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}"  # [acct2-fh]
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}" ${NGL_VK_SHADER_INCLUDES}  # [acct2-fh]
        COMMENT "Compiling ${shader} to SPIR-V")                                            # [acct2-fh]
    list(APPEND NGL_VK_SHADERS "${spirv}")                                                  # [acct2-fh]
endforeach()                                                                                # [acct2-fh]
# [acct2-bro] 2026-11-22 rn113b: mesh.frag again with the cut-outs' coverage under MSAA, for the mesh pipelines'
# MSAA twins alone (src/ngl_vk.cpp msaa_twin); every one-sample pipeline keeps mesh.frag.inc
set(NGL_VK_MSAA_MESH_SPIRV "${NGL_VK_SHADER_DIR}/mesh_msaa.frag.inc")                          # [acct2-bro]
add_custom_command(                                                                         # [acct2-bro]
    OUTPUT "${NGL_VK_MSAA_MESH_SPIRV}"                                                      # [acct2-bro]
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${NGL_VK_SHADER_DIR}"                     # [acct2-bro]
    COMMAND "${NGL_VK_GLSLC}" -mfmt=c -DNGL_VK_MSAA_COVERAGE -fshader-stage=frag            # [acct2-bro]
            -o "${NGL_VK_MSAA_MESH_SPIRV}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/mesh.frag"  # [acct2-bro]
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/mesh.frag" ${NGL_VK_SHADER_INCLUDES}  # [acct2-bro]
    COMMENT "Compiling mesh.frag with the cut-outs' coverage to SPIR-V")                    # [acct2-bro]
list(APPEND NGL_VK_SHADERS "${NGL_VK_MSAA_MESH_SPIRV}")                                     # [acct2-bro]
# [acct2-bro] 2026-11-22 rn113: MSAA's depth pass (ngl_vk.h ngl_vk_set_msaa; src/ngl_vk.cpp msaa_resolve_depth)
foreach(shader msaa_depth.frag)                                                            # [acct2-bro]
    set(spirv "${NGL_VK_SHADER_DIR}/${shader}.inc")                                         # [acct2-bro]
    add_custom_command(                                                                     # [acct2-bro]
        OUTPUT "${spirv}"                                                                   # [acct2-bro]
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${NGL_VK_SHADER_DIR}"                 # [acct2-bro]
        COMMAND "${NGL_VK_GLSLC}" -mfmt=c -o "${spirv}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}"  # [acct2-bro]
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}" ${NGL_VK_SHADER_INCLUDES}  # [acct2-bro]
        COMMENT "Compiling ${shader} to SPIR-V")                                            # [acct2-bro]
    list(APPEND NGL_VK_SHADERS "${spirv}")                                                  # [acct2-bro]
endforeach()                                                                                # [acct2-bro]

# [camoconv-1221] 2026-12-22: mesh.frag again with a weapon camo painted on before the light (shaders/camo_paint.glsl),
# for the draws that wear one alone (src/scene/camo_paint.cpp); every other pipeline keeps the builds above
set(NGL_VK_CAMO_MESH_SPIRV "${NGL_VK_SHADER_DIR}/mesh_camo.frag.inc")
add_custom_command(
    OUTPUT "${NGL_VK_CAMO_MESH_SPIRV}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${NGL_VK_SHADER_DIR}"
    COMMAND "${NGL_VK_GLSLC}" -mfmt=c -DNGL_VK_CAMO_PAINT -fshader-stage=frag
            -o "${NGL_VK_CAMO_MESH_SPIRV}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/mesh.frag"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/mesh.frag" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/camo_paint.glsl"
            ${NGL_VK_SHADER_INCLUDES}
    COMMENT "Compiling mesh.frag with a weapon camo painted on to SPIR-V")
list(APPEND NGL_VK_SHADERS "${NGL_VK_CAMO_MESH_SPIRV}")

# [rexglue-native thread2] 2026-12-01 weapon-p1, debug builds of shaders above: mesh.vert and grass.vert
# without the cross-pass invariance (NGL_VK_LOOSE_POSITION: the A/B switch ngl_vk_debug_loose_positions), and mesh.frag's
# three builds with the one-pixel depth probe (NGL_VK_ZPROBE, ngl_vk_debug_zprobe; see mesh.frag). Each
# row: source, built name, two defines (the same one twice when there is only one); glslc takes the stage from the name.
foreach(variant "mesh.vert;mesh_loose.vert;NGL_VK_LOOSE_POSITION;NGL_VK_LOOSE_POSITION"     # [thread2 weapon-p1]
                "grass.vert;grass_loose.vert;NGL_VK_LOOSE_POSITION;NGL_VK_LOOSE_POSITION"   # [thread2 weapon-p1]
                "mesh.frag;mesh_zprobe.frag;NGL_VK_ZPROBE;NGL_VK_ZPROBE"                    # [thread2 weapon-p1]
                "mesh.frag;mesh_four_sets_zprobe.frag;NGL_VK_FOUR_SETS;NGL_VK_ZPROBE"       # [thread2 weapon-p1]
                "mesh.frag;mesh_msaa_zprobe.frag;NGL_VK_MSAA_COVERAGE;NGL_VK_ZPROBE")       # [thread2 weapon-p1]
    list(GET variant 0 source)                                                              # [thread2 weapon-p1]
    list(GET variant 1 built)                                                               # [thread2 weapon-p1]
    list(GET variant 2 define)                                                              # [thread2 weapon-p1]
    list(GET variant 3 also)                                                                # [thread2 weapon-p1]
    set(spirv "${NGL_VK_SHADER_DIR}/${built}.inc")                                          # [thread2 weapon-p1]
    add_custom_command(                                                                     # [thread2 weapon-p1]
        OUTPUT "${spirv}"                                                                   # [thread2 weapon-p1]
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${NGL_VK_SHADER_DIR}"                 # [thread2 weapon-p1]
        COMMAND "${NGL_VK_GLSLC}" -mfmt=c "-D${define}" "-D${also}"                         # [thread2 weapon-p1]
                -o "${spirv}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${source}"               # [thread2 weapon-p1]
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${source}" ${NGL_VK_SHADER_INCLUDES} # [thread2 weapon-p1]
        COMMENT "Compiling ${source} (${define} ${also}) to SPIR-V")                        # [thread2 weapon-p1]
    list(APPEND NGL_VK_SHADERS "${spirv}")                                                  # [thread2 weapon-p1]
endforeach()                                                                                # [thread2 weapon-p1]

add_library(ngl_vk STATIC src/ngl_vk.cpp ${NGL_VK_SHADERS})
target_include_directories(ngl_vk PUBLIC include PRIVATE "${NGL_VK_SHADER_DIR}")
# [rexglue-native] 2026-11-09: the headers for ngl_vk and for what includes ngl_vk_backend.h (and Big Red One's window
# code), as Vulkan::Vulkan gave them; dlopen's library on Linux (the C library itself on newer ones)
target_include_directories(ngl_vk SYSTEM PUBLIC "${NGL_VK_VULKAN_INCLUDE_DIR}")          # [rexglue-native]
target_link_libraries(ngl_vk PRIVATE ${CMAKE_DL_LIBS})                                    # [rexglue-native]
# The renderer is C++17 with the GNU extensions, as its C was C11 with them (-std=gnu++17, was -std=gnu11); set
# here so a game's own C++ standard (the SDK games ask for C++23) never changes how the renderer is read.
set_target_properties(ngl_vk PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS ON)
# The switches the source is always compiled with (no exceptions, no run-time type information, float maths as
# written) are in src/compile_options.txt, one per line with the reason for each, so that a tool compiling the
# renderer outside CMake reads the same list.
set(NGL_VK_COMPILE_OPTIONS_FILE "${CMAKE_CURRENT_SOURCE_DIR}/src/compile_options.txt")
file(STRINGS "${NGL_VK_COMPILE_OPTIONS_FILE}" NGL_VK_COMPILE_OPTIONS REGEX "^-")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${NGL_VK_COMPILE_OPTIONS_FILE}")
target_compile_options(ngl_vk PRIVATE ${NGL_VK_COMPILE_OPTIONS})
