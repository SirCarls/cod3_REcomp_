/* NGL on Vulkan: the presenter, the first piece of the renderer both ports share.
 *
 * It draws one 32-bit picture, scaled to fit and centered, into a picture of its own (the target), and keeps a copy
 * of the target where the host can read it. 2D quads and 3D meshes draw into the same target. With a window
 * (ngl_vk_set_window) each finished target is also shown in it. */
#pragma once
#include <stdint.h>

/* [rexglue-native thread2] 2026-12-01 winfit: C linkage for C++ callers (FH's C++ F2 failed to link
 * ngl_vk_set_window_overlay without it), as ngl_vk_backend.h; an outer extern "C" around the include is harmless. */
#ifdef __cplusplus
extern "C" {
#endif

/* The interface is in the topic headers below, in this order (the one 2,069-line header cut up, nothing
 * reordered or rewritten). Games include this file only. */
#include "ngl_vk/startup.h"                     /* starting the renderer, on a device of its own or on the host's, and the pipeline cache file */
#include "ngl_vk/target.h"                      /* the target picture: handing it to the host, its size, MSAA, depth direction, effect counting, block-compressed textures */
#include "ngl_vk/window.h"                      /* the renderer's own window: present mode, scaling, sharpening, fit, overlay, reading it back */
#include "ngl_vk/textures_and_geometry.h"       /* pictures, textures, 2D quads and mesh geometry, and the pools they live in */
#include "ngl_vk/mesh_draw.h"                   /* one mesh draw (struct ngl_vk_mesh_draw), the frame's list of them, fades and light limits */
#include "ngl_vk/shadows_and_post_effects.h"    /* sun shadows, depth of field, tint, film, motion blur, glow, bloom, the extra blend modes and the screen warp */
#include "ngl_vk/lamp_lights.h"                 /* lamps: lights with a place, a reach and a shadow map of their own */
#include "ngl_vk/grass.h"                       /* Call of Duty 3's grass */
#include "ngl_vk/sea_water.h"                   /* the sea as World at War draws it: a far sheet and moving tiles */
#include "ngl_vk/cut_outs.h"                    /* closed shapes that keep the sea out of themselves */
#include "ngl_vk/readback_and_tuning.h"         /* reading the target back, the upload and wait counters, anisotropic filtering */
#include "ngl_vk/debug_and_probes.h"            /* proof-only switches and the probes that read depth back */

/* Frees everything ngl_vk_init (or ngl_vk_init_on_device) made. */
void ngl_vk_shutdown(void);

#ifdef __cplusplus
}  /* extern "C" */
#endif
