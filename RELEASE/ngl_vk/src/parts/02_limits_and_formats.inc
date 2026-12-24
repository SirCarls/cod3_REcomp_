/* Part of ngl_vk.c (included there, in order; lines 179-351 of the one-file version): the sizes, formats and bit layouts used throughout, and the CHECK macro. */

#define TARGET_FORMAT   VK_FORMAT_R8G8B8A8_UNORM
#define DEPTH_FORMAT    VK_FORMAT_D32_SFLOAT
/* [acct2-bro] 2026-11-22 rn113: MSAA (ngl_vk_set_msaa): the pipelines that get multisampled twins (msaa_slot), and
 * the most samples the multisampled target may hold (a 3840x2160 picture with four) */
enum { MSAA_MESH, MSAA_CULL_CW, MSAA_CULL_CCW, MSAA_TWINS };
#define MSAA_MOST_SAMPLES (3840ull * 2160ull * 4ull)
#define PICTURE_FORMAT  VK_FORMAT_B8G8R8A8_UNORM     /* X8R8G8B8 in memory: blue, green, red, unused */
#define BYTES_PER_PIXEL 4u
#define WAIT_NS         5000000000ull               /* 5 s: a draw that takes longer has hung */
#define MAX_SWAP_IMAGES 8u                          /* a window's swapchain images */
#define MAX_VERTICES    (8192u * 6u)                /* 8192 quads a draw */
#define MAX_TEXTURES    2048u                       /* textures made with ngl_vk_texture */
#define DOF_SETS        2u                          /* the depth of field's two blurred pictures' sets */
#define POST_SETS       3u                          /* the tint's copy of the target, the last frame's (motion blur);
                                                     * [rexglue-native] 2026-11-11 rn47g: and the afterimage's kept
                                                     * picture (was 2) */
#define GLOW_SIZE       256u                        /* [rexglue-native] the sky glow's two targets, each way (make_glow) */
#define GLOW_MOST_BLURS 8u                          /* [rexglue-native] and the most blurs it draws (the game's levels: 4) */
#define BLOOM_MOST_BLURS 4u                         /* [cod2-native] 2026-11-24: the IW bloom's blurs (the game: 2 a set) */
#define OUTPUT_SETS     2u                          /* ngl_vk_output's: the target, the color table */
#define EMPTY_CUBE_SETS 1u                          /* [rexglue-native] rn34: the empty cube's (make_empty_cube) */
#define WINDOW_FX_SETS  4u                          /* [acct2-fh] the window's CAS / FSR 1: the target, the color
                                                     * table's image, its own 2 images */
#define MAX_TEXTURE_LEVELS 14u                      /* a texture's levels: 8192 x 8192 down to 1 x 1 */
#define MAX_MESHES      65536u                      /* meshes made with ngl_vk_mesh */
#define FRAME_CORNERS   (512u << 10)                /* a frame's own corners (skinned meshes), at the buffer's end */
/* corners all meshes share: the meshes' own (3.5M, as before), then two frames' own (side214: the frame being
   built writes one half while the GPU may still draw the last frame from the other, so it needn't wait) */
#define MESH_CORNERS    ((4u << 20) + FRAME_CORNERS)
#define CORNER_FLOATS   NGL_VK_CORNER_FLOATS        /* x, y, z, u, v, lightmap u, v, color, normal x, y, z */
#define MESH_TEXTURED   0x40000000u                 /* in a mesh draw's instance number: it samples its texture */
#define MESH_SHADING_SHIFT 28u                      /* and its shading, 2 bits */
#define MESH_ALPHA_TEST 0x80000000u                 /* and whether it is alpha-tested */
#define MESH_LIGHT_ONCE 0x08000000u                 /* and whether its lightmap or colors multiply once */
#define MESH_TINT       0x07FFFFFFu                 /* and its tint, the rest */
/* What a mesh draw's pixels add to its shading, bits 8-15 of its push constants' flags (mesh.frag's MODE_*) */
#define MESH_MODE_MIX       1u      /* the base texture and a second mixed (set 1) */
#define MESH_MODE_THIRD     2u      /* times a third texture (set 2) at the coordinates in the normal's place */
#define MESH_MODE_SHINY     4u      /* plus an environment map (set 1) */
#define MESH_MODE_MASKED    8u      /* the environment map times a mask (set 2) */
#define MESH_MODE_BY_ALPHA  16u     /* the mix also by the second texture's alpha */
#define MESH_MODE_BUMPED    32u     /* a normal map (set 1) bends the normal (Call of Duty 3's per-pixel lit models) */
#define MESH_MODE_SPECULAR  64u     /* and a highlight times a specular map (set 2) */
#define MESH_MODE_LIGHTMAP_SUN 128u /* Call of Duty 3's lightmapped world: the lightmap x (1 + up x the normal's up
                                     * part) + the sun x the lightmap's alpha (ngl_vk.h lightmap_scale) */
#define MESH_INDICES    (16u << 20)                 /* 16-bit indices all meshes share: 32 MB */
#define STAGING_HALF    ((VkDeviceSize)32u << 20)   /* side220: a frame's corners and indices on their way to the GPU */
#define MAX_STAGED_COPIES 4096u                     /* copies waiting in one half, for each of the two buffers */
/* [rexglue-native] 2026-11-09: batched textures (ngl_vk_set_batched_textures): a frame's new textures on their way */
#define TEXTURE_STAGING_HALF ((VkDeviceSize)48u << 20)
#define MAX_PENDING_TEXTURES 1024u                  /* new textures waiting in one half */
/* [rexglue-native thread2] 2026-12-01 drawcut: the frame's list's first size; it grows to the largest frame and stays
 * (ngl_vk_set_meshes: a frame's draws are never dropped; it was MAX_MESH_DRAWS, the rest left out) */
#define MESH_DRAWS_FIRST 16384u
#define DRAW_LIGHT_FLOATS 120u                      /* [thread2 f1-wind] 30 vec4s (was 92: 23 + WIND_FLOATS_AT's 7)
                                                     * a draw's own lights, 23 vec4s: 2 nearby lights (place in its
                                                     * mesh's space and inverse range, then color and whether it is
                                                     * there), the 9 irradiance rows (row 0's w 1 when there), the
                                                     * fabric's numbers (FABRIC_FLOATS_AT, 3 vec4s), (rn34) the gun
                                                     * metal's last ones (METAL_FLOATS_AT, 4 vec4s), (drawcut) the
                                                     * draw's two alpha tests and its marks (CUT_FLOATS_AT and
                                                     * TEST_FLOATS_AT, 1 vec4 each), its tint word (TINT_FLOATS_AT) */
/* [rexglue-native] 2026-11-09: where a slot holds the fabric's numbers (mesh.frag's FABRIC_AT, vec4 13): the swatch's
 * repeat, the diffuse scale, the highlights' power, 1 for a fabric draw; then the sheen's three powers and (rn30) the
 * shadow's floor; then (vec4 15) the shadow's fade with the view depth (ngl_vk.h fabric_shadow_floor) and (rn32) 1 for
 * the soldiers' skin, whose vec4 14 holds the edge lift, the specular map's scale and the noise swatch's share in the
 * sheen's place (ngl_vk.h noise_swatch) */
#define FABRIC_FLOATS_AT 52u
/* [rexglue-native] 2026-11-09 rn34: the gun metal (ngl_vk.h metal_cube) in the fabric's three vec4s: (texture_brightness,
 * Reflection_Amt, SpecularPower, 0: not fabric), (Metal_Hue's red, green, blue, the rim's edge), (the rim's scale, 0, 1
 * for metal, 1 when there is a scratch map); then from METAL_FLOATS_AT (vec4 16) the rim's color and the cube's bias,
 * and the world matrix's first three columns (vec4s 17 to 19: a direction in the mesh's space turned into world space,
 * one part each). rn36: the vehicles' detail-mapped metal (ngl_vk.h detail_map) as a fabric draw with no sheen
 * (powers 1) and vec4 15's w 1, the detail's repeat and the highlights' power in the swatch's and the fabric's places,
 * and at METAL_FLOATS_AT the normal map's and the detail's z scales. */
#define METAL_FLOATS_AT 64u
/* [rexglue-native thread2] 2026-12-01 drawcut: the draw's two alpha tests (ngl_vk.h cut_func, alpha_test_func) and
 * its marks, in a slot's last two vec4s (mesh.frag's and shadow.frag's CUT_AT and TEST_AT), small numbers as floats
 * (exact, and never a denormal's bits); zeros (any slot without them) read as none:
 *   vec4 20 (CUT_FLOATS_AT): the kill's ref, its compare (NGL_VK_CUT_*), its flags, the marks (DRAW_MARK_*);
 *   vec4 21 (TEST_FLOATS_AT): the fixed-function test's ref, compare and flags, and which alpha the shadow pass
 *   tests it on (SHADOW_ALPHA_*).
 * Their own vec4s: no kind of draw writes there, so a draw with lights keeps them and its tests in one slot. Moved
 * here from the push constants, whose 128 bytes (the least every device has) are all in use: the fourth light's color
 * word carried the cut and a draw with four lights lost it (BRO's flicker); the two marks had the flags' bits 29 and
 * 30, which the slot's number now needs. */
#define CUT_FLOATS_AT 80u
#define TEST_FLOATS_AT 84u
/* [rexglue-native thread2] 2026-12-01 drawcut v4: the draw's tint word (MESH_TINT, the shading, MESH_TEXTURED,
 * MESH_ALPHA_TEST, MESH_LIGHT_ONCE: what rode in as its first instance) in vec4 22 as two 16-bit halves (high, low;
 * exact as floats), then the shadow pass's two bits (SHADOW_TINT_*), 0. The first instance now carries the draw's slot
 * number, a whole 32-bit word (mesh.vert reads the word back from the slot). */
#define TINT_FLOATS_AT 88u
/* [thread2 f1-wind] 2026-12-01: the draw's foliage sway (ngl_vk.h wind), vec4s 23 to 29 (mesh.vert's WIND_AT):
 *   vec4s 23-25: the world matrix's columns x, y, z (a corner's world coordinate = dot(column.xyz, corner) + column.w);
 *   vec4s 26-28: the world matrix's inverse, columns x, y, z of its 3 x 3 part (a move in the world back into the
 *   mesh's own space: object = (dot(column0, move), dot(column1, move), dot(column2, move)));
 *   vec4 29: wind[0..2] and 1 when the draw sways; all 0: none (written every frame for every draw: mesh.vert reads it
 *   for every corner; vec4s 23-28 only when it sways, and read only then). */
#define WIND_FLOATS_AT 92u
#define SHADOW_TINT_TEXTURED 1u     /* the shadow pass samples the base texture (draw_shadow's MESH_TEXTURED) */
#define SHADOW_TINT_ALPHA_TEST 2u   /* and the draw is alpha-tested (draw_shadow's MESH_ALPHA_TEST) */
#define DRAW_MARK_CORNER_TIMES_MAP 1u   /* [waw-decomp] 2026-11-24: its alpha is its corners' x its base texture's
                                         * (corner_alpha 2; was PUSH_CORNER_TIMES_MAP, the flags' bit 29) */
#define DRAW_MARK_FAR_FADE 2u           /* [acct2-bro] 2026-11-28 proven1128 (2): dissolved before the far plane
                                         * (far_fade; was PUSH_FAR_FADE, the flags' bit 30) */
/* [rexglue-native thread2 vmalign] 2026-12-07 part B (1): the level-of-detail dither (ngl_vk.h lod_dither, lod_alpha)
 * in the marks above the low four bits: 16 a dithered draw, 32 the outgoing level, bits 6-13 the salt, bits 14-23 the
 * alpha x 1023 (mesh.frag lod_dither_keeps). At most 2^24 - 1: exact as a float. */
#define DRAW_MARK_LOD_DITHER 16u
#define DRAW_MARK_LOD_OUTGOING 32u
#define DRAW_MARK_LOD_SALT_SHIFT 6u
#define DRAW_MARK_LOD_ALPHA_SHIFT 14u
#define SHADOW_ALPHA_NONE 0u            /* the shadow pass doesn't make the fixed-function test (the draw's final
                                         * alpha is made by shading it doesn't have: the glass, the waters) */
#define SHADOW_ALPHA_TEXTURE 1u         /* on the base texture's alpha (1 untextured) */
#define SHADOW_ALPHA_TEXTURE_CORNERS 2u /* on that x the corners' alpha */
#define SHADOW_ALPHA_CORNERS 3u         /* on the corners' alpha alone */
#define MESH_SETS_FABRIC 7u                         /* the mesh layout's sets with the fabric's two (4 and 5) and
                                                     * (rn34) the gun metal's cube (6) */
/* [rexglue-native thread2] 2026-12-01 drawcut v4: every draw of the frame has a slot, draw i's being i + 1, its number
 * passed as the draw's first instance (a whole 32-bit word: no bit field limits it). The slots' buffer grows with the
 * frame's list (doubling, made anew between frames: grow_draw_slots) and then stays: no per-frame allocation once
 * grown, no limit but memory. (Before: MAX_DRAW_LIGHT_SLOTS 4,096 draws a frame with lights of their own, the rest
 * drawn without them; v2/v3's 15-bit slot field.) A slot's lights' part is zeroed only where an earlier frame wrote it
 * (slot_lights_written), so a frame writes 48 bytes for a draw without lights. */
#define DRAW_SLOTS_FIRST 16384u
/* [bo1-render] 2026-11-30 C12, merged with drawcut v4 for tr8: every draw has a slot now (no slot limit, no
 * 13-bit field), so C12's A/B limit is on the draws given lights of their own: at most draw_light_limit a frame
 * (ngl_vk_set_draw_light_limit; 0, the default: no limit), counted for ngl_vk_draw_light_stats and the [slots] lines */
static uint32_t draw_light_limit = 0xFFFFFFFFu;
/* [rexglue-native thread2 useglow] 2026-12-07: ngl_vk_set_add_color_on (0: no draw's add_color is read) */
static int add_color_on = 0;
static uint32_t c12_lights_placed;      /* this frame's draws given their own lights */
static uint64_t caps_light_frames;      /* frames with draws left without their lights by the limit */
#define MAX_GRASS_PATCHES 1024u                     /* grass patches a frame */
/* [rexglue-native thread2] 2026-12-01 tr8: with NGL_VK_GRASS_SIZED (CoD3 only; every other port builds as before,
 * with the fixed arrays above), the patch arrays of the views in use are allocated by ngl_vk_set_grass_capacity, at
 * a level load or when a player joins or leaves, to the level's own patch count, never per frame;
 * GRASS_PATCHES_MOST is then that capacity (0 until it is set). */
#if defined(NGL_VK_GRASS_SIZED)
#define GRASS_PATCHES_MOST (vk.grass_capacity)
#else
#define GRASS_PATCHES_MOST MAX_GRASS_PATCHES
#endif
#define SHADOW_SIZE     2048u                       /* the sun's shadow map, a side */
/* [rexglue-native thread2] 2026-11-24 split: a map's uniform block, as the one map's buffer was: the lookup (16
 * floats), the bias, a texel, 0, 0, and room to 32 floats */
#define SHADOW_UNIFORM_BYTES ((VkDeviceSize)(32u * sizeof(float)))
#define SHADOW_BIAS     0.0004f                     /* how much nearer the sun a caster must be (of its depth range) */
/* What a frame's main pass waits for before it clears and writes the target and the depth: the last frame's depth
 * tests, its copies of the target (out for the host, into the window) and ngl_vk_output's reads of it */
#define TARGET_LAST_USES (VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT | \
                          VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT)

#define CHECK(call)                                                                 \
    do {                                                                            \
        VkResult result_ = (call);                                                  \
        if (result_ != VK_SUCCESS) {                                                \
            fprintf(stderr, "[ngl_vk] %s failed (%d)\n", #call, (int)result_);      \
            return -1;                                                              \
        }                                                                           \
    } while (0)

/* A non-dispatchable Vulkan handle (VkImage, VkImageView) from the 64-bit value ngl_vk.h passes it as: a pointer on
 * 64-bit builds, a 64-bit integer on 32-bit ones */
#if UINTPTR_MAX > 0xFFFFFFFFu
#define HANDLE_FROM_BITS(type, bits) ((type)(uintptr_t)(bits))
#else
#define HANDLE_FROM_BITS(type, bits) ((type)(bits))
#endif

