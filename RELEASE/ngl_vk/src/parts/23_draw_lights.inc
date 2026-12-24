/* Part of ngl_vk.c (included there, in order; lines 5383-5954 of the one-file version): each draw's lights, tint, wind and alpha tests written for the shader. */

/* [rexglue-native thread2] 2026-12-01 drawcut: one test (func, ref, flags) checked: func one of NGL_VK_CUT_NEVER to
 * _ALWAYS with a finite ref, else none (0): a ref that isn't a number would keep nothing or everything by accident */
static void checked_test(uint8_t *func, float *ref, uint8_t *flags, uint8_t allowed_flags)
{
    if (*func < NGL_VK_CUT_NEVER || *func > NGL_VK_CUT_ALWAYS || !(*ref - *ref == 0.0f)) {  /* (no math.h here) */
        *func = NGL_VK_CUT_NONE;
        *flags = 0;
        return;
    }
    *flags &= allowed_flags;
}

/* [rexglue-native thread2] 2026-12-01 drawcut: the draw's two tests (ngl_vk.h), written back into the frame's copy of
 * the draw. The kill: cut_func when it is a compare, else alpha_cut as the pixels it kept before (the shaders kept the
 * alpha above the cut less half a step, the half in fp32 as here: C's float arithmetic and SPIR-V's OpFSub both round
 * correctly). The fixed-function test: alpha_test_func when it is a compare, else final_cut, as before the same way. */
static void resolve_tests(struct ngl_vk_mesh_draw *d)
{
    const float half_step = 0.5f / 255.0f;

    if ((d->cut_func < NGL_VK_CUT_NEVER || d->cut_func > NGL_VK_CUT_ALWAYS) && d->alpha_cut > 0.0f &&
        d->alpha_cut <= 1.0f) {
        d->cut_func = NGL_VK_CUT_GREATER;
        d->cut_ref = d->alpha_cut - half_step;
        d->cut_flags = 0;
    }
    if ((d->alpha_test_func < NGL_VK_CUT_NEVER || d->alpha_test_func > NGL_VK_CUT_ALWAYS) &&
        (d->final_cut & 0xFFFFFF00u) == NGL_VK_FINAL_CUT && (d->final_cut & 0xFFu)) {
        d->alpha_test_func = NGL_VK_CUT_GREATER;
        d->alpha_test_ref = (float)(d->final_cut & 0xFFu) / 255.0f - half_step;
        d->alpha_test_flags = 0;
    }
    checked_test(&d->cut_func, &d->cut_ref, &d->cut_flags, NGL_VK_CUT_ANY_MODE | NGL_VK_CUT_ROUND_8BIT);
    checked_test(&d->alpha_test_func, &d->alpha_test_ref, &d->alpha_test_flags, NGL_VK_CUT_ROUND_8BIT);
}

/* [rexglue-native thread2 vmalign] 2026-12-07 part B (1): the level-of-detail dither's marks (DRAW_MARK_LOD_*), 0 for
 * a draw without one (another tag, or an alpha that is not 0 to 1: also a NaN) */
static uint32_t lod_dither_marks(const struct ngl_vk_mesh_draw *d)
{
    if ((d->lod_dither & 0xFFFF0000u) != NGL_VK_LOD_DITHER_TAG || !(d->lod_alpha >= 0.0f && d->lod_alpha <= 1.0f))
        return 0u;
    return DRAW_MARK_LOD_DITHER | ((d->lod_dither & NGL_VK_LOD_DITHER_OUTGOING) ? DRAW_MARK_LOD_OUTGOING : 0u) |
           (d->lod_dither & NGL_VK_LOD_DITHER_SALT_MASK) << DRAW_MARK_LOD_SALT_SHIFT |
           (uint32_t)(d->lod_alpha * 1023.0f + 0.5f) << DRAW_MARK_LOD_ALPHA_SHIFT;
}

/* [rexglue-native thread2] 2026-12-01 drawcut: the draw's marks (DRAW_MARK_*); [vmalign] 2026-12-07: and its
 * level-of-detail dither */
static uint32_t draw_marks(const struct ngl_vk_mesh_draw *d)
{
    return (d->corner_alpha == NGL_VK_CORNER_TIMES_MAP ? DRAW_MARK_CORNER_TIMES_MAP : 0u) |
           (d->far_fade ? DRAW_MARK_FAR_FADE : 0u) | lod_dither_marks(d);
}

/* [rexglue-native thread2] 2026-12-01 drawcut: which alpha the shadow pass makes the fixed-function test on: the final
 * alpha mesh.frag makes, where the shadow pass can make it too (the base texture's, the corners', both multiplied: as
 * mesh.frag's corner_alpha, vertex-colored and unlit branches have it); none where only the picture's shading makes it
 * (the glass, the waters) */
static uint32_t shadow_alpha_of(const struct ngl_vk_mesh_draw *d)
{
    const uint32_t shading = d->shading & 3u;

    if (lens_draw(d) || water_draw(d))
        return SHADOW_ALPHA_NONE;
    if (d->corner_alpha == NGL_VK_CORNER_TIMES_MAP)
        return SHADOW_ALPHA_TEXTURE_CORNERS;
    if (d->corner_alpha)
        return SHADOW_ALPHA_CORNERS;
    if (shading == NGL_VK_SHADE_VERTEX_COLOR)
        return SHADOW_ALPHA_TEXTURE_CORNERS;
    if (shading == NGL_VK_SHADE_UNLIT)      /* rn41q: an effect with NGL_VK_TINT_MAP_ALPHA has the map's alone */
        return (d->tint & (NGL_VK_TINT_EFFECT | NGL_VK_TINT_MAP_ALPHA)) == (NGL_VK_TINT_EFFECT | NGL_VK_TINT_MAP_ALPHA)
                   ? SHADOW_ALPHA_TEXTURE : SHADOW_ALPHA_TEXTURE_CORNERS;
    return SHADOW_ALPHA_TEXTURE;
}

/* [rexglue-native thread2] 2026-12-01 drawcut: the draw's tests and marks into a slot's last two vec4s, whole (a slot's
 * vec4s from an earlier frame are written over; zeros: none) */
static void put_tests(float *slot, const struct ngl_vk_mesh_draw *d)
{
    slot[CUT_FLOATS_AT] = d->cut_func ? d->cut_ref : 0.0f;
    slot[CUT_FLOATS_AT + 1] = (float)d->cut_func;
    slot[CUT_FLOATS_AT + 2] = (float)d->cut_flags;
    slot[CUT_FLOATS_AT + 3] = (float)draw_marks(d);
    slot[TEST_FLOATS_AT] = d->alpha_test_func ? d->alpha_test_ref : 0.0f;
    slot[TEST_FLOATS_AT + 1] = (float)d->alpha_test_func;
    slot[TEST_FLOATS_AT + 2] = (float)d->alpha_test_flags;
    slot[TEST_FLOATS_AT + 3] = d->alpha_test_func ? (float)shadow_alpha_of(d) : 0.0f;
}

/* [rexglue-native thread2] 2026-12-01 drawcut: binding 3 of every set that has it (each map's shadow set, the effect
 * layer's) pointed at the slots' buffer, after grow_draw_slots made it anew */
static void point_draw_lights(void)
{
    VkDescriptorBufferInfo lights_info = { VK_NULL_HANDLE, 0, VK_WHOLE_SIZE };
    VkWriteDescriptorSet writes[NGL_VK_SUN_SHADOWS + 1];
    uint32_t count = 0;

    lights_info.buffer = vk.draw_lights;
    for (uint32_t map = 0; map <= NGL_VK_SUN_SHADOWS; map++) {
        VkDescriptorSet set = map < NGL_VK_SUN_SHADOWS ? vk.shadow_sets[map] : vk.effect_shadow_set;
        VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };

        if (!set)
            continue;
        write.dstSet = set;
        write.dstBinding = 3;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        write.pBufferInfo = &lights_info;
        writes[count++] = write;
    }
    if (count)
        vkUpdateDescriptorSets(vk.device, count, writes, 0, NULL);
}

/* [rexglue-native thread2] 2026-12-01 drawcut v4: the slots' buffer made large enough for `wanted` slots (doubling),
 * all zero, every set's binding 3 pointed at it. Called only from ngl_vk_set_meshes after finish_frame and before any
 * slot of the frame is written: the GPU has finished with the old buffer and no command buffer is being recorded
 * (each recording function begins, ends and submits its own), so the old one can go and the sets can be written. 0
 * when made (or already large enough). */
static int grow_draw_slots(uint32_t wanted)
{
    uint32_t capacity = vk.draw_slot_capacity;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    float *data = NULL;
    uint8_t *written;

    if (wanted <= capacity)
        return 0;
    while (capacity < wanted)
        capacity = capacity <= 0x7FFFFFFFu ? capacity * 2u : wanted;
    written = (uint8_t *)calloc(capacity, 1);
    if (!written)
        return -1;
    if (make_host_buffer((VkDeviceSize)capacity * DRAW_LIGHT_FLOATS * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                         &buffer, &memory, (void **)&data)) {
        free(written);
        return -1;
    }
    memset(data, 0, (size_t)capacity * DRAW_LIGHT_FLOATS * sizeof(float));
    vkUnmapMemory(vk.device, vk.draw_light_memory);
    vkDestroyBuffer(vk.device, vk.draw_lights, NULL);
    vkFreeMemory(vk.device, vk.draw_light_memory, NULL);
    free(vk.slot_lights_written);
    vk.draw_lights = buffer;
    vk.draw_light_memory = memory;
    vk.draw_light_data = data;
    vk.slot_lights_written = written;
    vk.draw_slot_capacity = capacity;
    point_draw_lights();
    fprintf(stderr, "[ngl_vk] the draws' slots grew to %u (%u KiB)\n", capacity,
            (unsigned)((uint64_t)capacity * DRAW_LIGHT_FLOATS * sizeof(float) >> 10));
    return 0;
}

/* [rexglue-native thread2] 2026-12-01 drawcut v4: the tint word a draw's first instance carried (draw_meshes' former
 * expression, unchanged): its tint, shading, whether it samples its texture, its alpha test, its light once */
static uint32_t mesh_tint_word(const struct ngl_vk_mesh_draw *d)
{
    const int textured = d->texture && d->texture <= vk.texture_count;
    const int lightmapped = d->lightmap && d->lightmap <= vk.texture_count;
    const uint32_t shading = d->shading == NGL_VK_SHADE_LIGHTMAP && !lightmapped ? NGL_VK_SHADE_LIGHT
                                                                                 : d->shading & 3u;

    return (d->tint & MESH_TINT) | shading << MESH_SHADING_SHIFT | (textured ? MESH_TEXTURED : 0u) |
           (d->alpha == NGL_VK_ALPHA_TEST ? MESH_ALPHA_TEST : 0u) |
           /* [rexglue-native stlo 2026-11-16] a decal list's cut-out surface */
           (d->blend == NGL_VK_BLEND_DECAL && d->decal_alpha == NGL_VK_ALPHA_TEST ? MESH_ALPHA_TEST : 0u) |
           /* [rexglue-native stlo 2026-11-17] and a depth-writing one's */
           (d->blend == NGL_VK_BLEND_DECAL_DEPTH && d->decal_alpha == NGL_VK_ALPHA_TEST ? MESH_ALPHA_TEST : 0u) |
           (d->light_once ? MESH_LIGHT_ONCE : 0u);
}

/* [rexglue-native thread2] 2026-12-01 drawcut v4: the draw's tint word and the shadow pass's bits (draw_shadow's
 * former first instance: textured, and alpha-tested by its alpha mode alone) into its slot's vec4 22 */
static void put_tint(float *slot, const struct ngl_vk_mesh_draw *d)
{
    const uint32_t word = mesh_tint_word(d);
    const int textured = d->texture && d->texture <= vk.texture_count;

    slot[TINT_FLOATS_AT] = (float)(word >> 16);
    slot[TINT_FLOATS_AT + 1] = (float)(word & 0xFFFFu);
    slot[TINT_FLOATS_AT + 2] = (float)((textured ? SHADOW_TINT_TEXTURED : 0u) |
                                       (d->alpha == NGL_VK_ALPHA_TEST ? SHADOW_TINT_ALPHA_TEST : 0u));
    /* [rexglue-native thread2 useglow] 2026-12-07: the draw's added color (ngl_vk.h add_color) in vec4 22's w, unused
     * until now (mesh.vert and shadow.frag read .x to .z): red, green and blue as 8 bits each, exact as a float (under
     * 2^24), 0 for none. Written for every draw (put_tint runs for each draw of the frame in draw_meshes' slot loop), so
     * a slot never keeps an earlier frame's color; 0 unless ngl_vk_set_add_color_on(1) (the other games' draws). */
    {
        uint32_t packed = 0;
        for (int c = 0; c < 3 && add_color_on; ++c) {
            const float v = d->add_color[c];
            const uint32_t q = v > 0.0f ? (v >= 1.0f ? 255u : (uint32_t)(v * 255.0f + 0.5f)) : 0u;
            packed |= q << (8 * c);
        }
        slot[TINT_FLOATS_AT + 3] = (float)packed;
    }
}

/* [thread2 f1-wind] 2026-12-01: the draw's sway into its slot (WIND_FLOATS_AT): its world matrix and that matrix's
 * inverse when it sways (wind[3] 1, finite numbers and an invertible world), and vec4 29 always (0: no sway) */
static void put_wind(float *slot, const struct ngl_vk_mesh_draw *d)
{
    float *wind = slot + WIND_FLOATS_AT;
    double inverse[16];
    int sways = d->wind[3] == 1.0f && d->wind[0] - d->wind[0] == 0.0f &&     /* (x - x is 0 only when x is finite) */
                d->wind[1] - d->wind[1] == 0.0f && d->wind[2] - d->wind[2] == 0.0f &&
                inverted(d->world, inverse);

    memset(wind + 24, 0, 4 * sizeof(float));
    if (!sways)
        return;
    for (int axis = 0; axis < 3; axis++) {      /* row vectors (Direct3D's): world = corner x world */
        wind[4 * axis] = d->world[axis];
        wind[4 * axis + 1] = d->world[4 + axis];
        wind[4 * axis + 2] = d->world[8 + axis];
        wind[4 * axis + 3] = d->world[12 + axis];
        wind[12 + 4 * axis] = (float)inverse[axis];
        wind[12 + 4 * axis + 1] = (float)inverse[4 + axis];
        wind[12 + 4 * axis + 2] = (float)inverse[8 + axis];
        wind[12 + 4 * axis + 3] = 0.0f;
    }
    wind[24] = d->wind[0];
    wind[25] = d->wind[1];
    wind[26] = d->wind[2];
    wind[27] = 1.0f;
}

/* A draw's own lights into this frame's slot (DRAW_LIGHT_FLOATS): its nearby lights, each place into its mesh's own
 * space (the world matrix's inverse; the world's meshes are rigid, so the range needs no scaling), then its irradiance
 * rows (already in the mesh's space), then (rexglue-native) the fabric's numbers, or (rn34) the gun metal's; the slot's
 * number (1 up) goes to the draw's push flags, 0: none. */
static int place_draw_lights(const struct ngl_vk_mesh_draw *d, float *slot)
{
    double inverse[16];
    uint32_t count = (d->point_light_count & 0xFFFFu) < 2 ? (d->point_light_count & 0xFFFFu) : 2;
    int rows = d->irradiance_rows == 9;
    int fabric = fabric_draw(d);
    int lens = !fabric && lens_draw(d);     /* rn40 */
    int water = !fabric && !lens && water_draw(d);  /* [waw-decomp] */
    int lookup = !fabric && !lens && !water && lookup_draw(d);  /* [waw-decomp] */
    int grid = !fabric && !lens && !water && grid_draw(d);      /* [waw-decomp] */
    int detail_add = !fabric && !lens && !water && detail_add_draw(d);  /* [waw-decomp] */
    int world_lookup = !fabric && !lens && !water && world_lookup_draw(d);  /* [waw-decomp] */
    int world_normal = !fabric && !lens && !water && world_normal_draw(d);  /* [waw-decomp] 2026-11-11 */
    int env_scaled = env_scaled_draw(d);    /* [acct2-bro] 2026-11-22 rn111 */

    if (!slot || c12_lights_placed >= draw_light_limit)     /* C12's A/B; drawcut v4: draw i's own slot */
        return 0;
    if (count && !inverted(d->world, inverse))
        count = 0;
    /* [waw-decomp] water, lookup, grid, detail_add, world_lookup */
    if (!count && !rows && !fabric && !lens && !water && !lookup && !grid && !detail_add && !world_lookup &&
        !world_normal && !env_scaled)   /* [waw-decomp] 2026-11-11; [acct2-bro] 2026-11-22 rn111 */
        return 0;
    memset(slot, 0, CUT_FLOATS_AT * sizeof(float));    /* drawcut v4: the lights' part (the rest: set_meshes) */
    for (uint32_t k = 0; k < count; k++) {
        const float *l = d->point_light[k];

        for (int column = 0; column < 3; column++)      /* row vector x inverse (Direct3D's row by row) */
            slot[8 * k + column] = (float)(l[0] * inverse[column] + l[1] * inverse[4 + column] +
                                           l[2] * inverse[8 + column] + inverse[12 + column]);
        slot[8 * k + 3] = l[3];
        slot[8 * k + 4] = l[4];
        slot[8 * k + 5] = l[5];
        slot[8 * k + 6] = l[6];
        slot[8 * k + 7] = 1.0f;
    }
    for (int row = 0; rows && row < 9; row++) {         /* vec4s 4 to 12 */
        slot[16 + 4 * row] = d->irradiance[row][0];
        slot[16 + 4 * row + 1] = d->irradiance[row][1];
        slot[16 + 4 * row + 2] = d->irradiance[row][2];
    }
    slot[16 + 3] = rows ? 1.0f : 0.0f;
    /* [acct2-bro] 2026-11-21 rn101: the game's own normal map frame (ngl_vk.h game_bump_frame): the ninth row's
     * w 1 (mesh.frag reads it only with row 0's w 1; the light grid below fills these vec4s on its own draws,
     * with row 0's w 0) */
    if (rows && d->game_bump_frame)
        slot[16 + 4 * 8 + 3] = 1.0f;
    /* [waw-decomp] the rows' third-degree term (ngl_vk.h irradiance_cubic): row 1's w 1, and at METAL_FLOATS_AT its
     * three axes, each with one part of its color as its w. Not for the draws whose own numbers are there. */
    if (rows && !fabric && !lens && !water && !grid &&
        (d->irradiance_cubic_axes[0][0] != 0.0f || d->irradiance_cubic_axes[0][1] != 0.0f ||
         d->irradiance_cubic_axes[0][2] != 0.0f)) {
        slot[16 + 4 + 3] = 1.0f;
        for (int axis = 0; axis < 3; axis++) {
            slot[METAL_FLOATS_AT + 4 * axis] = d->irradiance_cubic_axes[axis][0];
            slot[METAL_FLOATS_AT + 4 * axis + 1] = d->irradiance_cubic_axes[axis][1];
            slot[METAL_FLOATS_AT + 4 * axis + 2] = d->irradiance_cubic_axes[axis][2];
            slot[METAL_FLOATS_AT + 4 * axis + 3] = d->irradiance_cubic[axis];
        }
    }
    if (detail_add) {   /* [waw-decomp] the detail map's numbers (ngl_vk.h detail_add_map): the second fabric vec4's
                         * y, z and w (its repeat and its offset; a lookup draw has its x), the third's w 2 (1 is
                         * the fabric's detail kind and the scratched metal) */
        slot[FABRIC_FLOATS_AT + 5] = d->detail_add_repeat[0];
        slot[FABRIC_FLOATS_AT + 6] = d->detail_add_repeat[1];
        slot[FABRIC_FLOATS_AT + 7] = d->detail_add_offset;
        slot[FABRIC_FLOATS_AT + 11] = 2.0f;
    }
    if (grid) {     /* [waw-decomp] the light grid (ngl_vk.h grid_cube) in the rows' place: vec4s 4 to 6 the turn's
                     * three rows, vec4 6's w 1 (vec4 4's w 0: no rows), vec4s 7 to 12 the six sets of four colors */
        memset(slot + 16, 0, 9 * 4 * sizeof(float));
        for (int row = 0; row < 3; row++)
            for (int part = 0; part < 3; part++)
                slot[16 + 4 * row + part] = d->grid_turn[row][part];
        slot[16 + 4 * 2 + 3] = 1.0f;
        memcpy(slot + 16 + 4 * 3, d->grid_colors, 6 * 4 * sizeof(float));
    }
    if (fabric && metal_draw(d)) {  /* rn34: the gun metal (METAL_FLOATS_AT's comment) */
        const float *w = d->world;

        slot[FABRIC_FLOATS_AT] = d->metal_brightness;
        slot[FABRIC_FLOATS_AT + 1] = d->metal_reflection;
        slot[FABRIC_FLOATS_AT + 2] = d->metal_power;
        slot[FABRIC_FLOATS_AT + 3] = 0.0f;                  /* not fabric */
        slot[FABRIC_FLOATS_AT + 4] = d->metal_hue[0];
        slot[FABRIC_FLOATS_AT + 5] = d->metal_hue[1];
        slot[FABRIC_FLOATS_AT + 6] = d->metal_hue[2];
        slot[FABRIC_FLOATS_AT + 7] = d->metal_rim_edge;
        slot[FABRIC_FLOATS_AT + 8] = d->metal_rim_scale;
        slot[FABRIC_FLOATS_AT + 10] = 1.0f;                 /* metal */
        slot[FABRIC_FLOATS_AT + 11] = metal_scratched(d) ? 1.0f : 0.0f;
        /* [rexglue-native-guns] 2026-11-11: the game's blur of the reflection (0: none) */
        slot[FABRIC_FLOATS_AT + 9] = d->metal_cube_blur;
        /* [acct2-bro] 2026-11-21 rn102: below 0, the game's own gradients (ngl_vk.h metal_cube_game_gradients) */
        if (d->metal_cube_game_gradients && d->metal_cube_blur > 0.0f)
            slot[FABRIC_FLOATS_AT + 9] = -d->metal_cube_blur;
        slot[METAL_FLOATS_AT] = d->metal_rim[0];
        slot[METAL_FLOATS_AT + 1] = d->metal_rim[1];
        slot[METAL_FLOATS_AT + 2] = d->metal_rim[2];
        slot[METAL_FLOATS_AT + 3] = d->metal_cube_bias;
        /* Direct3D's row vectors: a direction's world part is the sum of its parts x that column's, row by row */
        for (int part = 0; part < 3; part++) {
            slot[METAL_FLOATS_AT + 4 + 4 * part] = w[part];
            slot[METAL_FLOATS_AT + 5 + 4 * part] = w[4 + part];
            slot[METAL_FLOATS_AT + 6 + 4 * part] = w[8 + part];
        }
        /* [acct2-bro] 2026-11-11: the mask's grey floor (ngl_vk.h metal_mask_floor; 0: none), in the w beside the
         * world matrix's first column */
        slot[METAL_FLOATS_AT + 7] = d->metal_mask_floor;
        /* [acct2-bro] 2026-11-12: the normal map's depth (ngl_vk.h metal_normal_depth; 0: none), in the w beside the
         * world matrix's second column */
        slot[METAL_FLOATS_AT + 11] = d->metal_normal_depth;
    } else if (fabric && detail_draw(d)) {  /* rn36: the vehicles' detail-mapped metal (METAL_FLOATS_AT's comment) */
        slot[FABRIC_FLOATS_AT] = d->detail_repeat;
        slot[FABRIC_FLOATS_AT + 1] = 1.0f;                  /* the base as it is */
        slot[FABRIC_FLOATS_AT + 2] = d->detail_specular_power;
        slot[FABRIC_FLOATS_AT + 3] = 1.0f;
        slot[FABRIC_FLOATS_AT + 4] = 1.0f;                  /* no sheen */
        slot[FABRIC_FLOATS_AT + 5] = 1.0f;
        slot[FABRIC_FLOATS_AT + 6] = 1.0f;
        slot[FABRIC_FLOATS_AT + 7] = d->fabric_shadow_floor;
        slot[FABRIC_FLOATS_AT + 8] = d->fabric_shadow_fade;
        slot[FABRIC_FLOATS_AT + 11] = 1.0f;                 /* detail */
        slot[METAL_FLOATS_AT] = d->detail_normal_scale;
        slot[METAL_FLOATS_AT + 1] = d->detail_scale;
    } else if (fabric && vehicle_draw(d)) { /* rn39: the bumped vehicle parts, as a fabric draw with no sheen (the base
                                             * as it is); at METAL_FLOATS_AT the normal map's scale, its w 1 */
        slot[FABRIC_FLOATS_AT] = 1.0f;
        slot[FABRIC_FLOATS_AT + 1] = 1.0f;                  /* the base as it is */
        slot[FABRIC_FLOATS_AT + 2] = d->vehicle_specular_power;
        slot[FABRIC_FLOATS_AT + 3] = 1.0f;
        slot[FABRIC_FLOATS_AT + 4] = 1.0f;                  /* no sheen */
        slot[FABRIC_FLOATS_AT + 5] = 1.0f;
        slot[FABRIC_FLOATS_AT + 6] = 1.0f;
        slot[FABRIC_FLOATS_AT + 7] = d->fabric_shadow_floor;
        slot[FABRIC_FLOATS_AT + 8] = d->fabric_shadow_fade;
        slot[METAL_FLOATS_AT] = d->vehicle_normal_scale;
        slot[METAL_FLOATS_AT + 3] = 1.0f;                   /* a vehicle part */
        if (overlay_draw(d)) {  /* [rexglue-native] 2026-11-10 rn46m: the props' overlay: its scale (0: none) and
                                 * angle beside the normal's scale, its key color in the next vec4 */
            slot[METAL_FLOATS_AT + 1] = d->overlay_scale;
            slot[METAL_FLOATS_AT + 2] = d->overlay_angle;
            slot[METAL_FLOATS_AT + 4] = d->overlay_key[0];
            slot[METAL_FLOATS_AT + 5] = d->overlay_key[1];
            slot[METAL_FLOATS_AT + 6] = d->overlay_key[2];
        }
        if (d->k98) {   /* [acct2-bro] 2026-11-15 rn99a: the K98 shader (ngl_vk.h k98): vec4 18 its tint and light
                         * scale, vec4 19 its specular color and 1 (the gun metal's world columns' place, which a
                         * vehicle part doesn't use) */
            slot[METAL_FLOATS_AT + 8] = d->k98_tint[0];
            slot[METAL_FLOATS_AT + 9] = d->k98_tint[1];
            slot[METAL_FLOATS_AT + 10] = d->k98_tint[2];
            slot[METAL_FLOATS_AT + 11] = d->k98_light_scale;
            slot[METAL_FLOATS_AT + 12] = d->k98_specular[0];
            slot[METAL_FLOATS_AT + 13] = d->k98_specular[1];
            slot[METAL_FLOATS_AT + 14] = d->k98_specular[2];
            slot[METAL_FLOATS_AT + 15] = 1.0f;
        }
    } else if (fabric) {       /* [rexglue-native] vec4s 13 and 14 (mesh.frag's FABRIC_AT) */
        slot[FABRIC_FLOATS_AT] = d->fabric_swatch_repeat;
        slot[FABRIC_FLOATS_AT + 1] = d->fabric_diffuse_scale;
        slot[FABRIC_FLOATS_AT + 2] = d->fabric_specular_power;
        slot[FABRIC_FLOATS_AT + 3] = 1.0f;
        slot[FABRIC_FLOATS_AT + 4] = d->fabric_sheen[0];
        slot[FABRIC_FLOATS_AT + 5] = d->fabric_sheen[1];
        slot[FABRIC_FLOATS_AT + 6] = d->fabric_sheen[2];
        slot[FABRIC_FLOATS_AT + 7] = d->fabric_shadow_floor;   /* rn30: the third-person uniforms (21168F53BCF9D156) */
        slot[FABRIC_FLOATS_AT + 8] = d->fabric_shadow_fade;
        if (skin_draw(d)) {     /* rn32: the soldiers' skin (3949D29E09A78AA1), in the sheen's place */
            slot[FABRIC_FLOATS_AT + 4] = d->skin_edge_lift;
            slot[FABRIC_FLOATS_AT + 5] = d->skin_specular_scale;
            slot[FABRIC_FLOATS_AT + 6] = d->skin_noise_mix;
            slot[FABRIC_FLOATS_AT + 9] = 1.0f;
            /* rn40x: the woven swatch's repeat (vec4 15's z, which only the metal and the glass read otherwise, and
             * they aren't fabric draws), 0: none */
            slot[FABRIC_FLOATS_AT + 10] = skin_woven(d) ? d->skin_swatch_repeat : 0.0f;
            /* rn40y: the terminator's bias and scale at METAL_FLOATS_AT (the metal's, the detail's and the vehicles'
             * place; a skin draw is none of those), 0: none */
            slot[METAL_FLOATS_AT] = d->skin_terminator_bias;
            slot[METAL_FLOATS_AT + 1] = d->skin_terminator_scale;
            /* [acct2-bro] 2026-11-12 rn60a: its own tint (ngl_vk.h skin_tint; 0 0 0: none) in the next vec4, the
             * place of the gun metal's first world column, which a skin draw doesn't use */
            slot[METAL_FLOATS_AT + 4] = d->skin_tint[0];
            slot[METAL_FLOATS_AT + 5] = d->skin_tint[1];
            slot[METAL_FLOATS_AT + 6] = d->skin_tint[2];
        }
    } else if (lens) {  /* rn40: the glass (ngl_vk.h lens_cube): at FABRIC_FLOATS_AT (rn40e: 1 for the opaque eyes,
                         * the reflection's scale, the highlights' power, 0: not fabric), (the sun's color, rn40e: the
                         * shadow's floor), (rn40e: the shadow's fade, 0, 1: a cube, 0); at METAL_FLOATS_AT the sun's
                         * place in the mesh's own space and the cube's bias, then the world matrix's three columns as
                         * the gun metal's, rn40e: their w's lens_tint */
        double to_mesh[16];
        const float *w = d->world;
        const float *place = d->lens_sun_place;
        int placed = inverted(d->world, to_mesh);

        slot[FABRIC_FLOATS_AT] = d->lens_opaque ? 1.0f : 0.0f;
        slot[FABRIC_FLOATS_AT + 1] = d->lens_reflection;
        slot[FABRIC_FLOATS_AT + 2] = d->lens_power;
        slot[FABRIC_FLOATS_AT + 3] = d->lens_opaque ? (float)d->lens_show : 0.0f;    /* rn40m: a check */
        for (int part = 0; part < 3; part++)    /* no sun where its place can't be turned into the mesh's space */
            slot[FABRIC_FLOATS_AT + 4 + part] = placed ? d->lens_sun_color[part] : 0.0f;
        slot[FABRIC_FLOATS_AT + 7] = d->lens_shadow_floor;
        slot[FABRIC_FLOATS_AT + 8] = d->lens_shadow_fade;
        slot[FABRIC_FLOATS_AT + 10] = 1.0f;                 /* a cube */
        for (int column = 0; placed && column < 3; column++)    /* row vector x inverse, as the point lights' */
            slot[METAL_FLOATS_AT + column] = (float)(place[0] * to_mesh[column] + place[1] * to_mesh[4 + column] +
                                                     place[2] * to_mesh[8 + column] + to_mesh[12 + column]);
        slot[METAL_FLOATS_AT + 3] = d->lens_cube_bias;
        for (int part = 0; part < 3; part++) {
            slot[METAL_FLOATS_AT + 4 + 4 * part] = w[part];
            slot[METAL_FLOATS_AT + 5 + 4 * part] = w[4 + part];
            slot[METAL_FLOATS_AT + 6 + 4 * part] = w[8 + part];
            slot[METAL_FLOATS_AT + 7 + 4 * part] = d->lens_tint[part];
        }
        if (d->lens_opaque == 2) {  /* [acct2-bro] 2026-11-22 SP lane, defect E: the scopes' tinted glass (ngl_vk.h
                                     * lens_tint_map): at FABRIC_FLOATS_AT 2 (3: no tint map, taken as white) and
                                     * lens_color_scale in the w; no shadow's floor; lens_out_scale in the third
                                     * vec4's x, y and w (the fade's place, and the water's two, which a glass leaves
                                     * unread; its z stays 1: a cube) */
            int mapped = d->lens_tint_map && d->lens_tint_map <= vk.texture_count;

            slot[FABRIC_FLOATS_AT] = mapped ? 2.0f : 3.0f;
            slot[FABRIC_FLOATS_AT + 3] = d->lens_color_scale;
            slot[FABRIC_FLOATS_AT + 7] = 0.0f;
            slot[FABRIC_FLOATS_AT + 8] = d->lens_out_scale[0];
            slot[FABRIC_FLOATS_AT + 9] = d->lens_out_scale[1];
            slot[FABRIC_FLOATS_AT + 11] = d->lens_out_scale[2];
        }
    } else if (water && d->cod3_water) {    /* [acct2-bro] 2026-11-13 rn86a: Call of Duty 3's water (ngl_vk.h
                                             * cod3_water): at FABRIC_FLOATS_AT (its color, 0), (the reflection's
                                             * color, 0), (0, 1: water, 0: not a lens, -1: Call of Duty 3's); at
                                             * METAL_FLOATS_AT the two ripple layers (scale, offset u, offset v; the
                                             * bump's scale after the first, the cube's bias after the second), (the
                                             * Fresnel numbers, the opacity), (the highlights' power, 0, 0, 0) */
        for (int part = 0; part < 3; part++) {
            slot[FABRIC_FLOATS_AT + part] = d->cod3_water_color[part];
            slot[FABRIC_FLOATS_AT + 4 + part] = d->cod3_water_reflection[part];
            slot[METAL_FLOATS_AT + part] = d->cod3_water_ripple[0][part];
            slot[METAL_FLOATS_AT + 4 + part] = d->cod3_water_ripple[1][part];
            slot[METAL_FLOATS_AT + 8 + part] = d->cod3_water_fresnel[part];
        }
        slot[METAL_FLOATS_AT + 3] = d->cod3_water_bump;
        slot[METAL_FLOATS_AT + 7] = d->cod3_water_cube_bias;
        slot[METAL_FLOATS_AT + 11] = d->cod3_water_opacity;
        slot[METAL_FLOATS_AT + 12] = d->cod3_water_power;
        slot[FABRIC_FLOATS_AT + 9] = 1.0f;
        slot[FABRIC_FLOATS_AT + 11] = -1.0f;
    } else if (water) { /* [waw-decomp] the water (ngl_vk.h water_cube): at FABRIC_FLOATS_AT (its color, 0: not
                         * fabric), (the sun's color, 0), (0, 1: water, 0: not a lens, 0); at METAL_FLOATS_AT the
                         * way toward the sun */
        for (int part = 0; part < 3; part++) {
            slot[FABRIC_FLOATS_AT + part] = d->water_color[part];
            slot[FABRIC_FLOATS_AT + 4 + part] = d->water_sun_color[part];
            slot[METAL_FLOATS_AT + part] = d->water_sun_toward[part];
        }
        slot[FABRIC_FLOATS_AT + 9] = 1.0f;
    } else if (lookup) {    /* [waw-decomp] a model with a highlights' lookup (ngl_vk.h specular_lookup): at
                             * FABRIC_FLOATS_AT (the highlights' color, 0: not fabric), (a shadowed highlight's share,
                             * 0, 0, 0), (0, 1: a lookup, 0: not metal, 0) */
        for (int part = 0; part < 3; part++)
            slot[FABRIC_FLOATS_AT + part] = d->specular_lookup_color[part];
        slot[FABRIC_FLOATS_AT + 4] = d->specular_lookup_shadowed;
        slot[FABRIC_FLOATS_AT + 9] = 1.0f;
    } else if (world_lookup) {  /* [waw-decomp] a world surface with a highlights' lookup: the same places as a
                                 * model's (the highlights' color; a shadowed highlight's share), its mark the third
                                 * fabric vec4's x 1 (y stays 0: in a lightmapped draw's slot y 1 is the water's) */
        for (int part = 0; part < 3; part++)
            slot[FABRIC_FLOATS_AT + part] = d->specular_lookup_color[part];
        slot[FABRIC_FLOATS_AT + 4] = d->specular_lookup_shadowed;
        slot[FABRIC_FLOATS_AT + 8] = 1.0f;
    }
    if (world_normal)   /* [waw-decomp] 2026-11-11: a world surface drawn by its normal map (ngl_vk.h
                         * world_normal_map): that mark 2 with a highlight, -1 without one */
        slot[FABRIC_FLOATS_AT + 8] = world_lookup ? 2.0f : -1.0f;
    if (world_normal && world_bump_draw(d)) {   /* [acct2-bro] 2026-11-12: Call of Duty 3's way (ngl_vk.h
                                                 * world_bump_scale): that mark -2, and in the first fabric vec4
                                                 * the map's scale, the detail's scale, its repeat (0: no detail
                                                 * map) and the frame's test bits */
        slot[FABRIC_FLOATS_AT + 8] = -2.0f;
        slot[FABRIC_FLOATS_AT + 0] = d->world_bump_scale;
        slot[FABRIC_FLOATS_AT + 1] = d->world_detail_scale;
        slot[FABRIC_FLOATS_AT + 2] = world_bump_detail_draw(d) ? d->world_detail_repeat : 0.0f;
        slot[FABRIC_FLOATS_AT + 3] = (float)(d->world_bump_frame & 7u);
    }
    if (env_scaled) {   /* [acct2-bro] 2026-11-22 rn111: the slot's last vec4 (no other kind of this draw's writes
                         * there): the tint, and the strength in w (above 0 says the vec4 is in use) */
        slot[METAL_FLOATS_AT + 12] = d->env_tint[0];
        slot[METAL_FLOATS_AT + 13] = d->env_tint[1];
        slot[METAL_FLOATS_AT + 14] = d->env_tint[2];
        slot[METAL_FLOATS_AT + 15] = d->env_strength;
    }
    return 1;
}


/* [acct2-bro] 2026-11-29 C12: the limits of a frame's meshes, logged when first reached and again at the 10th, 100th,
 * ... frame that reaches them (Big Red One's and ngl_side's [caps] lines). [rexglue-native thread2] 2026-12-01 drawcut
 * v4: MAX_MESH_DRAWS and MAX_DRAW_LIGHT_SLOTS are gone (the list and the slots grow); what is left is a failed
 * allocation (out of memory): the draws past what could be held are left out, and that is logged. */
static uint64_t caps_mesh_frames;

static int caps_tenth(uint64_t n)
{
    while (n >= 10 && n % 10 == 0)
        n /= 10;
    return n == 1;
}

/* [bo1-render] 2026-11-30 C12: counted as well as logged (ngl_vk_draw_light_stats): the most slots one frame
 * took, the draws and the frames that found them all taken; and each new most past a multiple of 512 is logged once
 * ([slots]), so a run's log says how near the limit it came even when nothing was refused. */
static uint32_t slots_peak, slots_peak_said;
static uint64_t slots_refused_draws;

void ngl_vk_draw_light_stats(uint32_t *peak, uint32_t *limit, uint64_t *refused_draws, uint64_t *refused_frames)
{
    if (peak)
        *peak = slots_peak;
    if (limit)
        *limit = draw_light_limit;
    if (refused_draws)
        *refused_draws = slots_refused_draws;
    if (refused_frames)
        *refused_frames = caps_light_frames;
}

/* ngl_vk.h; 0: no limit (tr8 merge with drawcut v4: every draw has a slot, so no slot count bounds it) */
void ngl_vk_set_draw_light_limit(uint32_t limit)
{
    limit = limit ? limit : 0xFFFFFFFFu;
    if (limit != draw_light_limit)
        fprintf(stderr, "[ngl_vk] [slots] the draws' own lights limited to %u slots (was %u)\n", limit,
                draw_light_limit);
    draw_light_limit = limit;
}
