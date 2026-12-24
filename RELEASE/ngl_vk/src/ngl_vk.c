/* The renderer is compiled as C++ since step 2 of its conversion (plan: ngl_vk/docs/MODULE-MAP.md). Its source
 * is ngl_vk.cpp, beside this file. This file is kept only so that a build script that still names ngl_vk.c stops
 * here with a clear message instead of building an old copy of the renderer. */
#error "ngl_vk.c is no longer the renderer: compile src/ngl_vk.cpp as C++ (see ngl_vk/README.md)"
