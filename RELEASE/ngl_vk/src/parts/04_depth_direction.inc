/* Part of ngl_vk.cpp (included there, in order; lines 915-968 of the one-file version): the proof switches that change
 * the pipelines' shaders. Which way depth runs, and what follows from it, is the class DepthDirection
 * (../scene/depth_direction.h) since step 6. */

/* [rexglue-native thread2] 2026-12-01 weapon-p1: the pipelines' shader builds. loose_positions (proof only, removed at
 * landing with its builds): the vertex shaders without `invariant gl_Position`, as before weapon-p1. It has a wanted
 * value (the caller's) and a built one (the pipelines in use), changed together with the depth convention by
 * apply_reversed_depth at the next draw; so is the one-pixel probe (../probes/pixel_probe.h), the fragment shaders' other
 * builds. */
static int loose_positions_wanted, loose_positions_built;
/* [rexglue-native thread2] 2026-12-01 tr8 (PROOF ONLY, removed at landing): grass.vert's PLAIN_MULTIPLY (constant 4)
 * for ngl_vk_debug_grass_plain_multiply, built and wanted as the loose positions are */
static int grass_plain_wanted, grass_plain_built;
#define GRASS_PLAIN_MULTIPLY_CONSTANT_ID 4u
static const int32_t grass_plain_one = 1;
static const VkSpecializationMapEntry grass_plain_entry = { GRASS_PLAIN_MULTIPLY_CONSTANT_ID, 0, sizeof(int32_t) };
static const VkSpecializationInfo grass_plain_special = { 1, &grass_plain_entry, sizeof(int32_t), &grass_plain_one };
