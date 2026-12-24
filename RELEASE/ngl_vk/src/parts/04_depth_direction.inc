/* Part of ngl_vk.c (included there, in order; lines 915-968 of the one-file version): which way depth runs (normal or reversed) and what follows from it. */

/* The shader stages' specialization for the scene's depth: NULL (as every pipeline had before) unless reversed */
static const VkSpecializationInfo *reversed_depth_shaders(void)
{
    return reversed_depth_built ? &reversed_depth_special : NULL;
}

/* The scene's depth test: nearer or level passes. Standard Z (near 0): LESS_OR_EQUAL; reversed (near 1): the
 * mirror, GREATER_OR_EQUAL. (The sun's shadow map is not the scene's: it keeps LESS_OR_EQUAL either way.) */
static VkCompareOp scene_depth_compare(void)
{
    return reversed_depth_built ? VK_COMPARE_OP_GREATER_OR_EQUAL : VK_COMPARE_OP_LESS_OR_EQUAL;
}

/* The scene's far end, what its depth (and the effect layer's) is cleared to: 1 in standard Z, 0 reversed */
static float scene_depth_far(void)
{
    return reversed_depth_built ? 0.0f : 1.0f;
}

/* The constant depth bias, in steps of the depth format, that pulls a decal one step toward the eye: toward the eye is
 * a smaller depth in standard Z (-1) and a larger one reversed (+1) */
static float toward_eye_bias(void)
{
    return reversed_depth_built ? 1.0f : -1.0f;
}

/* [rexglue-native thread2] 2026-12-01 weapon-p1: the pipelines' shader builds. loose_positions (proof only, removed at
 * landing with its builds): the vertex shaders without `invariant gl_Position`, as before weapon-p1. zprobe: the
 * fragment shaders with the one-pixel depth probe (debug). Each has a wanted value (the caller's) and a built one (the
 * pipelines in use), changed together with the depth convention by apply_reversed_depth at the next draw. camo_bias
 * (proof only): the camo pass pulled one depth step toward the eye, as before (draw_camo sets it per draw). */
static int loose_positions_wanted, loose_positions_built;
/* [rexglue-native thread2] 2026-12-01 tr8 (PROOF ONLY, removed at landing): grass.vert's PLAIN_MULTIPLY (constant 4)
 * for ngl_vk_debug_grass_plain_multiply, built and wanted as the loose positions are */
static int grass_plain_wanted, grass_plain_built;
#define GRASS_PLAIN_MULTIPLY_CONSTANT_ID 4u
static const int32_t grass_plain_one = 1;
static const VkSpecializationMapEntry grass_plain_entry = { GRASS_PLAIN_MULTIPLY_CONSTANT_ID, 0, sizeof(int32_t) };
static const VkSpecializationInfo grass_plain_special = { 1, &grass_plain_entry, sizeof(int32_t), &grass_plain_one };
static int zprobe_wanted, zprobe_built;
static int camo_bias_on;
static uint32_t zprobe_pixel[2];
static int zprobe_borrowed_stores;      /* the borrowed device has fragmentStoresAndAtomics (the caller says) */
static int make_shader(const uint32_t *code, size_t bytes, VkShaderModule *module);
static void zprobe_begin_frame(void);
static void zprobe_end_frame(void);
static int zprobe_asked_before_init;    /* ngl_vk's own device then turns the feature on when the GPU has it */

/* Whether this device can run the probe builds: a store from a fragment shader needs fragmentStoresAndAtomics */
static int zprobe_device_can(void)
{
    return vk.borrowed ? zprobe_borrowed_stores : vk.enabled_features.fragmentStoresAndAtomics;
}
