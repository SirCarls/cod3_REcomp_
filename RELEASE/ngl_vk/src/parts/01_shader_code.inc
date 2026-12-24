/* Part of ngl_vk.c (included there, in order; lines 59-178 of the one-file version): the SPIR-V of every shader. */
/* SPIR-V from shaders/, compiled when the library is built */
static const uint32_t quad_vert_spirv[] =
#include "quad.vert.inc"
;
static const uint32_t quad_frag_spirv[] =
#include "quad.frag.inc"
;
static const uint32_t quad2d_vert_spirv[] =
#include "quad2d.vert.inc"
;
static const uint32_t quad2d_frag_spirv[] =
#include "quad2d.frag.inc"
;
static const uint32_t mesh_vert_spirv[] =
#include "mesh.vert.inc"
;
static const uint32_t mesh_frag_spirv[] =
#include "mesh.frag.inc"
;
/* [rexglue-native] 2026-11-09: mesh.frag without the fabric (NGL_VK_FOUR_SETS), for a device that binds fewer than six
 * descriptor sets */
static const uint32_t mesh_four_sets_frag_spirv[] =
#include "mesh_four_sets.frag.inc"
;
static const uint32_t grass_vert_spirv[] =
#include "grass.vert.inc"
;
static const uint32_t grass_frag_spirv[] =
#include "grass.frag.inc"
;
static const uint32_t shadow_frag_spirv[] =
#include "shadow.frag.inc"
;
static const uint32_t dof_blur_frag_spirv[] =
#include "dof_blur.frag.inc"
;
static const uint32_t dof_mix_frag_spirv[] =
#include "dof_mix.frag.inc"
;
static const uint32_t tint_frag_spirv[] =
#include "tint.frag.inc"
;
static const uint32_t effect_depth_frag_spirv[] =  /* [rexglue-native] 2026-11-10: the effect layer (make_effect_layer) */
#include "effect_depth.frag.inc"
;
static const uint32_t effect_back_frag_spirv[] =   /* [rexglue-native] */
#include "effect_back.frag.inc"
;
static const uint32_t glow_first_frag_spirv[] =    /* [rexglue-native] 2026-11-10: the sky glow (make_glow) */
#include "glow_first.frag.inc"
;
static const uint32_t glow_blur_frag_spirv[] =     /* [rexglue-native] */
#include "glow_blur.frag.inc"
;
static const uint32_t glow_add_frag_spirv[] =      /* [rexglue-native] */
#include "glow_add.frag.inc"
;
static const uint32_t bloom_first_frag_spirv[] =   /* [cod2-native] 2026-11-24: the IW bloom (make_bloom) */
#include "bloom_first.frag.inc"
;
static const uint32_t bloom_blur_frag_spirv[] =    /* [cod2-native] */
#include "bloom_blur.frag.inc"
;
static const uint32_t sky_bleed_frag_spirv[] =     /* [cod2-native] 2026-11-24 g4: the IW sky bleed */
#include "sky_bleed.frag.inc"
;
static const uint32_t heat_warp_vert_spirv[] =     /* [rexglue-native-fx] 2026-11-11 fx1: the screen warp (make_heat) */
#include "heat_warp.vert.inc"
;
static const uint32_t heat_warp_frag_spirv[] =     /* [rexglue-native-fx] 2026-11-11 fx1 */
#include "heat_warp.frag.inc"
;
static const uint32_t output_frag_spirv[] =
#include "output.frag.inc"
;
static const uint32_t window_cas_frag_spirv[] =    /* [acct2-fh] 2026-11-14: the window's CAS and FSR 1 (window_fx) */
#include "window_cas.frag.inc"
;
static const uint32_t window_easu_frag_spirv[] =   /* [acct2-fh] */
#include "window_easu.frag.inc"
;
static const uint32_t window_rcas_frag_spirv[] =   /* [acct2-fh] */
#include "window_rcas.frag.inc"
;
static const uint32_t msaa_depth_frag_spirv[] =    /* [acct2-bro] 2026-11-22 rn113: MSAA's depth pass */
#include "msaa_depth.frag.inc"
;
static const uint32_t mesh_msaa_frag_spirv[] =     /* [acct2-bro] 2026-11-22 rn113b: the twins' mesh.frag */
#include "mesh_msaa.frag.inc"
;
static const uint32_t camo_vert_spirv[] =          /* [acct2-bro] 2026-11-22 Camo lane: the camo pass (make_camo) */
#include "camo.vert.inc"
;
static const uint32_t camo_frag_spirv[] =          /* [acct2-bro] 2026-11-22 Camo lane */
#include "camo.frag.inc"
;
/* [rexglue-native thread2] 2026-12-01 weapon-p1: the vertex shaders without the cross-pass invariance (proof only,
 * ngl_vk_debug_loose_positions; removed at landing) and the fragment shaders with the one-pixel depth probe
 * (ngl_vk_debug_zprobe; their own builds, see mesh.frag) */
static const uint32_t mesh_loose_vert_spirv[] =
#include "mesh_loose.vert.inc"
;
static const uint32_t camo_loose_vert_spirv[] =
#include "camo_loose.vert.inc"
;
static const uint32_t grass_loose_vert_spirv[] =
#include "grass_loose.vert.inc"
;
static const uint32_t mesh_zprobe_frag_spirv[] =
#include "mesh_zprobe.frag.inc"
;
static const uint32_t mesh_four_sets_zprobe_frag_spirv[] =
#include "mesh_four_sets_zprobe.frag.inc"
;
static const uint32_t mesh_msaa_zprobe_frag_spirv[] =
#include "mesh_msaa_zprobe.frag.inc"
;
static const uint32_t camo_zprobe_frag_spirv[] =
#include "camo_zprobe.frag.inc"
;
