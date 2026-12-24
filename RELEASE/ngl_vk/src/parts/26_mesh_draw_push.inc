/* Part of ngl_vk.c (included there, in order; lines 6464-6852 of the one-file version): what one mesh draw pushes to the shader; the shadow, camo and grass draws. */

/* The flags word of a mesh draw's push constants (mesh.frag's SCENE_LIGHT and the rest) */
#define PUSH_SCENE_LIGHT        1u      /* lit by the scene's lights, not the fixed one */
#define PUSH_MIRRORED           2u      /* the world matrix's determinant is negative */
#define PUSH_MORE_LIGHTS_SHIFT  2u      /* how many lights after the first (0 to 3), 2 bits */
#define PUSH_HELD               16u     /* the light held to 1 before the texture */
#define PUSH_SHADOWED           32u     /* the first light dimmed by the sun's shadow map */
#define PUSH_SOFT               64u     /* faded where it nears the opaque meshes behind it (soft_depth) */
#define PUSH_CORNER_ALPHA       128u    /* its alpha is its corners' alone (corner_alpha) */
#define PUSH_MODE_SHIFT         8u      /* the draw's MESH_MODE_* bits, 8 of them */
#define PUSH_FLOAT_COLOR        0x00010000u /* [rexglue-native thread2 helper impactmark] 2026-12-07: the corners' color in floats
                                             * (ngl_vk.h float_color); read by mesh.vert, which clears it */
#define PUSH_PAIR_SUM           0x00020000u /* [rexglue-native thread2 helper oldclasses] 2026-12-08 (BRO effects B3): two weighted textures
                                             * summed (ngl_vk.h pair_sum); read by mesh.frag */
#define PUSH_WORLD_BLEND        0x00040000u /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 4: CoD3's
                                             * cdWorldBlend (ngl_vk.h world_blend); read by mesh.frag */
#define PUSH_WHEEL_MARK         0x00080000u /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 5: CoD3's
                                             * cdWheelMark (ngl_vk.h wheel_mark); read by mesh.frag */
#define PUSH_DROP_CW            0x00100000u /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 7: a blended
                                             * draw's faces winding clockwise dropped (ngl_vk.h blended_cull) */
#define PUSH_DROP_CCW           0x00200000u /* batch 7: and those winding the other way (ngl_vk.h blended_cull) */
#define PUSH_COLOR_TWICE        0x00400000u /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 9: CoD3's
                                             * cdSimpleAlpha (ngl_vk.h color_twice); read by mesh.frag */
#define PUSH_METAL_SUM          0x00800000u /* batch 9: CoD3's cdAirplaneMetal (ngl_vk.h metal_sum); read by mesh.frag */
#define PUSH_SIMPLE_FOG         0x01000000u /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 10: CoD3's
                                             * cdSimple (ngl_vk.h simple_fog); read by mesh.frag */
/* [waw-decomp] 2026-11-24 (proposal): the slot took bits 16-28 (then corner_alpha 2 bit 29, proven1128's far fade bit
 * 30). [rexglue-native thread2] 2026-12-01 drawcut v4: the slot's number is the draw's first instance (a whole word),
 * corner_alpha 2 and the far fade are marks in the slot: bits 16-30 are free. */
#define PUSH_BILLBOARD          0x80000000u /* [rexglue-native-world] 2026-11-11 w1: a card turned to face the view
                                             * (ngl_vk.h billboard); read by mesh.vert, which clears it before
                                             * handing the flags on (drawcut v4: kept here, the flags' only
                                             * vertex-stage bit) */

/* A way toward a light as three 10-bit signed numbers (x in the low bits), scaled so its longest part is 511 (the
 * shader normalizes); 0 for none */
static uint32_t packed_toward(const float toward[3])
{
    float longest = 0.0f;
    uint32_t packed = 0;

    for (int i = 0; i < 3; i++) {
        float a = toward[i] < 0.0f ? -toward[i] : toward[i];

        if (a > longest)
            longest = a;
    }
    if (!(longest > 1e-20f) || !(longest < 1e30f))      /* none, or not a number */
        return 0;
    for (int i = 0; i < 3; i++) {
        float v = toward[i] / longest * 511.0f;
        int rounded = (int)(v < 0.0f ? v - 0.5f : v + 0.5f);

        packed |= ((uint32_t)rounded & 1023u) << (10 * i);
    }
    return packed;
}

/* A light's color, 0 to 4, as three 10-bit numbers (red in the low bits) */
static uint32_t packed_color(const float color[3])
{
    uint32_t packed = 0;

    for (int i = 0; i < 3; i++) {
        float v = color[i] * (1023.0f / 4.0f);

        packed |= (v > 0.0f ? (v < 1023.0f ? (uint32_t)(v + 0.5f) : 1023u) : 0u) << (10 * i);
    }
    return packed;
}

/* A mesh draw's push constants, 128 bytes (the least every device has): the world matrix (taken as affine: the
 * fourth column of a Direct3D world matrix is 0, 0, 0, 1) times the view-projection, row by row; the fog; the ambient
 * and the flags (PUSH_*: the scene's lights or the fixed one, mirrored, how many more lights, held to 1, and the
 * draw's MESH_MODE_* bits, mode, from draw_meshes); then for up to four lights the way toward each in the mesh's own
 * space, and their colors, packed. The shader lights by the corners' normals, or without them by the face's, taken
 * from the screen-space slopes of the mesh's own positions: that one faces the eye and turns over under a mirroring
 * world matrix, so the shader turns it back. As the games do (nglComputeObjectLights), a light goes into the mesh's
 * space as (-direction) x the world's inverse. */
static void push_mesh_draw(const struct ngl_vk_mesh_draw *d, uint32_t mode)
{
    static const float fixed_light[3] = { 0.35f, 0.25f, 0.9f };    /* toward it, from above (z is up) */
    const float *w = d->world;
    float matrix[16], inverse[9], determinant, turn;
    uint32_t push[32], flags = (mode & 255u) << PUSH_MODE_SHIFT;
    uint32_t more = d->lit ? (d->extra_light_count < 3 ? d->extra_light_count : 3) : 0;
    int invertible;

    /* ngl_vk_set_meshes' slot; [bo1-render] 2026-11-30 C12: masked to its 13 bits (at most 8191) */
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 4; column++) {
            float sum = row == 3 ? d->view_projection[12 + column] : 0.0f;

            for (int k = 0; k < 3; k++)
                sum += w[row * 4 + k] * d->view_projection[k * 4 + column];
            matrix[row * 4 + column] = sum;
        }
    }
    memcpy(push, matrix, sizeof matrix);
    memcpy(push + 16, d->fog, sizeof d->fog);
    memcpy(push + 19, &d->fog_color, sizeof d->fog_color);
    memcpy(push + 20, d->ambient, sizeof d->ambient);
    if (mode & MESH_MODE_LIGHTMAP_SUN) {    /* a lightmapped draw has no use for the ambient: its scale and up go there */
        const float scale[3] = { d->lightmap_scale, d->lightmap_up, 0.0f };

        memcpy(push + 20, scale, sizeof scale);
    }

    /* the 3x3's inverse by cofactors (rows of w) */
    inverse[0] = w[5] * w[10] - w[6] * w[9];
    inverse[1] = w[2] * w[9] - w[1] * w[10];
    inverse[2] = w[1] * w[6] - w[2] * w[5];
    inverse[3] = w[6] * w[8] - w[4] * w[10];
    inverse[4] = w[0] * w[10] - w[2] * w[8];
    inverse[5] = w[2] * w[4] - w[0] * w[6];
    inverse[6] = w[4] * w[9] - w[5] * w[8];
    inverse[7] = w[1] * w[8] - w[0] * w[9];
    inverse[8] = w[0] * w[5] - w[1] * w[4];
    determinant = w[0] * inverse[0] + w[1] * inverse[3] + w[2] * inverse[6];
    invertible = determinant > 1e-12f || determinant < -1e-12f;
    if (invertible && determinant < 0)
        flags |= PUSH_MIRRORED;
    /* [acct2-bro] 2026-11-13 rn67b: the nine numbers above are the inverse times the determinant. Under a mirroring
     * world matrix the determinant is below 0, so a way taken through them came out turned around and the mesh was
     * lit from its far side (the shader's normalize takes the size out, not the sign). turn puts the sign back. */
    turn = invertible && determinant < 0 ? -1.0f : 1.0f;
    for (uint32_t light = 0; light < 4; light++) {
        const float *direction = light == 0 ? d->light_direction : d->extra_light_direction[light - 1];
        const float *color = light == 0 ? d->light_color : d->extra_light_color[light - 1];
        float toward[3], in_mesh[3];

        if (light > more) {
            push[24 + light] = push[28 + light] = 0;
            continue;
        }
        for (int i = 0; i < 3; i++)
            toward[i] = d->lit ? -direction[i] : fixed_light[i];
        /* row vector x inverse; the inverse's 1/determinant scales (the shader normalizes) and, below 0, turns
         * the way around: turn (rn67b) */
        for (int column = 0; column < 3; column++)
            in_mesh[column] = invertible ? turn * (toward[0] * inverse[column] + toward[1] * inverse[3 + column] +
                                                   toward[2] * inverse[6 + column])
                                         : toward[column];
        push[24 + light] = packed_toward(in_mesh);
        push[28 + light] = packed_color(color);
    }
    if (mode & MESH_MODE_LIGHTMAP_SUN) {    /* the world's up (z) in the second light's place, turned as the lights are */
        float up[3] = { 0.0f, 0.0f, 1.0f };

        if (invertible)
            for (int column = 0; column < 3; column++)
                up[column] = turn * inverse[6 + column];    /* rn67b */
        push[25] = packed_toward(up);
        push[29] = 0;
    }
    /* [acct2-bro] 2026-11-29 audit C11: the base texture's address code (ngl_vk.h address) in the first light word's
     * top two bits, which packed_toward leaves 0 and mesh.frag's unpacked_toward never reads; mesh.frag reads the base
     * texture unwrapped for CLAMP and BORDER (base_addressed) */
    if ((d->address & 0xFFFF0000u) == NGL_VK_ADDRESS_TAG)
        push[24] |= ((d->address >> NGL_VK_ADDRESS_AT_TEXTURE) & 3u) << 30;
    /* [rexglue-native thread2 helper oldclasses] 2026-12-08 blendclamp (ngl_vk.h NGL_VK_ADDRESS_BLEND_CLAMP): the
     * second texture's CLAMP in the second light word's top two bits (packed_toward leaves them 0, unpacked_toward
     * never reads them), only where that texture fills set 1 (draw_meshes' `mixed`) and only for CLAMP, so every
     * other draw's push words are as before; mesh.frag's blend_addressed then reads it unwrapped. The set itself
     * needs no change: addressed_set and sampled_set give CLAMP the texture's edge-clamping set already. */
    if ((d->address & 0xFFFF0000u) == NGL_VK_ADDRESS_TAG &&
        ((d->address >> NGL_VK_ADDRESS_AT_BLEND_TEXTURE) & 3u) == NGL_VK_ADDRESS_CLAMP && d->texture &&
        d->texture <= vk.texture_count && d->blend_texture && d->blend_texture <= vk.texture_count)
        push[25] |= NGL_VK_ADDRESS_CLAMP << 30;
    if (d->lit)
        flags |= PUSH_SCENE_LIGHT | more << PUSH_MORE_LIGHTS_SHIFT | (d->light_saturate ? PUSH_HELD : 0u);
    if (sun_shadowed_now(d))    /* [rexglue-native thread2] 2026-11-24 split: its own map is set */
        flags |= PUSH_SHADOWED;
    if (d->soft_depth && vk.soft_live)
        flags |= PUSH_SOFT;
    if (d->corner_alpha)
        flags |= PUSH_CORNER_ALPHA;
    if (d->float_color)     /* impactmark (ngl_vk.h float_color) */
        flags |= PUSH_FLOAT_COLOR;
    if (d->pair_sum)        /* BRO B3 (ngl_vk.h pair_sum) */
        flags |= PUSH_PAIR_SUM;
    if (d->world_blend)     /* oldclasses batch 4 (ngl_vk.h world_blend) */
        flags |= PUSH_WORLD_BLEND;
    if (d->color_twice)     /* oldclasses batch 9 (ngl_vk.h color_twice) */
        flags |= PUSH_COLOR_TWICE;
    if (d->metal_sum)       /* oldclasses batch 9 (ngl_vk.h metal_sum) */
        flags |= PUSH_METAL_SUM;
    if (d->simple_fog)      /* oldclasses batch 10 (ngl_vk.h simple_fog) */
        flags |= PUSH_SIMPLE_FOG;
    if (d->wheel_mark)      /* oldclasses batch 5 (ngl_vk.h wheel_mark) */
        flags |= PUSH_WHEEL_MARK;
    if (d->blended_cull && d->alpha == NGL_VK_ALPHA_BLEND)  /* oldclasses batch 7 (ngl_vk.h blended_cull) */
        flags |= d->cull == NGL_VK_CULL_CW ? PUSH_DROP_CW : d->cull == NGL_VK_CULL_CCW ? PUSH_DROP_CCW : 0u;
    /* [waw-decomp] 2026-11-24 (proposal) corner_alpha 2 and [acct2-bro] proven1128 (2) far_fade: [rexglue-native
     * thread2] 2026-12-01 drawcut: in the draw's slot (put_tests, DRAW_MARK_*) */
    if (d->billboard)                       /* [rexglue-native-world] 2026-11-11 w1 */
        flags |= PUSH_BILLBOARD;
    /* [rexglue-native thread2] 2026-12-01 drawcut: the draw's alpha tests (alpha_cut, final_cut, cut_func,
     * alpha_test_func) are in its slot (resolve_tests, put_tests), no longer in the fourth light's color, which a
     * fourth light filled; mesh.frag takes the far fade only while the far is set (shadow.fades.y), as this did */
    push[23] = flags;
    vkCmdPushConstants(vk.commands, vk.mesh_layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof push, push);
}

/* The sun's shadow map, before the main pass: cleared to the far end, then (with a sun's shadow this frame) every
 * shadow caster that isn't blended drawn into it through the light's view-projection, depth only, its alpha test kept.
 * Run once with no shadow too, so the map is in its sampled layout before any mesh draw binds it. */
/* [rexglue-native thread2] 2026-11-24 split: per map (ngl_vk_set_sun_shadows): a map set this frame gets its pass and
 * its own casters (shadow_caster naming it, sun_map_of) through its own light; a map not set gets its clearing pass
 * once ever (once again after the maps grow: grow_sun_shadows marks them all not cleared) (so every layer is in its sampled layout before a set binds it) and nothing after, so the maps not in use
 * cost nothing per frame. Map 0 with ngl_vk_set_sun_shadow is recorded exactly as the one map was: its framebuffer is
 * its layer's, set 3 is shadow_set (map 0's: no caster reads it, shadow.frag declares no set 3, mesh.vert reads its
 * block only for a shadowed draw and casters are pushed unshadowed), and its casters are every caster with a value
 * that maps to 0, which with 0 and 1 is every caster as before. The maps' passes come one after another; the pass's
 * own dependencies order each against the reads of the frame before. Only the maps made (shadow_layers) are looked
 * at: 1 until they grow. */
/* [rexglue-native thread2] 2026-12-01 weapon-p1 (FOLIAGE.md F4c): the casters' base texture read as the color pass
 * reads it (its addressing and its game's filter); 0 (proof switch, ngl_vk_debug_shadow_addressing): every caster
 * wrapped by shadow.frag through the texture's own set, as before */
static int shadow_addressing_on = 1;
static VkDescriptorSet sampled_set(uint32_t n, uint32_t byte, uint32_t code, int border, VkDescriptorSet fallback);
static VkDescriptorSet addressed_set(uint32_t n, uint32_t code, int border, VkDescriptorSet fallback);
static uint32_t address_code(const struct ngl_vk_mesh_draw *d, int at);

void ngl_vk_debug_shadow_addressing(int on)
{
    shadow_addressing_on = on != 0;
}

static void draw_shadow(void)
{
    VkRenderPassBeginInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkClearValue clear;
    VkViewport view = { 0.0f, 0.0f, (float)SHADOW_SIZE, (float)SHADOW_SIZE, 0.0f, 1.0f };
    VkRect2D whole = { { 0, 0 }, { SHADOW_SIZE, SHADOW_SIZE } };
    VkDeviceSize no_offset = 0;
    VkDescriptorSet untextured = vk.texture_count ? vk.textures[1].set : vk.set;

    clear.depthStencil.depth = 1.0f;
    clear.depthStencil.stencil = 0;
    pass.renderPass = vk.shadow_pass;
    pass.renderArea = whole;
    pass.clearValueCount = 1;
    pass.pClearValues = &clear;
    for (uint32_t map = 0; map < vk.shadow_layers; map++) {     /* (the maps made: 1 until they grow) */
        const int live = (vk.shadow_on >> map & 1u) != 0;
        VkDescriptorSet bound = VK_NULL_HANDLE;     /* each map's pass binds its sets anew, as the one pass did */

        if (!live && (vk.shadow_cleared >> map & 1u))
            continue;
        pass.framebuffer = vk.shadow_framebuffers[map];
        vkCmdBeginRenderPass(vk.commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
        if (live && vk.draw_count) {
            vkCmdSetViewport(vk.commands, 0, 1, &view);
            vkCmdSetScissor(vk.commands, 0, 1, &whole);
            vkCmdBindPipeline(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_shadow_pipeline);
            vkCmdBindVertexBuffers(vk.commands, 0, 1, &vk.mesh_corners, &no_offset);
            vkCmdBindIndexBuffer(vk.commands, vk.mesh_indices, 0, VK_INDEX_TYPE_UINT16);
            vkCmdBindDescriptorSets(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 3, 1,
                                    &vk.shadow_set, 0, NULL);
            for (uint32_t i = 0; i < vk.draw_count; i++) {
                const struct ngl_vk_mesh_draw *d = &vk.draws[i];
                int textured = d->texture && d->texture <= vk.texture_count;
                VkDescriptorSet set = textured ? vk.textures[d->texture].set : untextured;
                struct ngl_vk_mesh_draw caster;

                if (!d->shadow_caster || sun_map_of(d->shadow_caster) != map || !d->mesh || d->mesh > vk.mesh_count ||
                    d->alpha == NGL_VK_ALPHA_BLEND)
                    continue;
                /* [rexglue-native thread2] 2026-12-01 weapon-p1 (F4c): the base texture's set as draw_meshes gives
                 * it (the draw's own addressing and filter), so a clamped or bordered cut-out casts the shape it
                 * shows; shadow.frag wraps only what the color pass wraps (the address bits pushed below) */
                if (shadow_addressing_on && textured) {
                    if (d->sampling_tag == NGL_VK_SAMPLING_TAG)
                        set = sampled_set(d->texture, d->sampling[NGL_VK_SAMPLING_AT_TEXTURE],
                                          address_code(d, NGL_VK_ADDRESS_AT_TEXTURE), 1, set);
                    else if ((d->address & 0xFFFF0000u) == NGL_VK_ADDRESS_TAG)
                        set = addressed_set(d->texture, address_code(d, NGL_VK_ADDRESS_AT_TEXTURE), 1, set);
                }
                if (set != bound) {
                    vkCmdBindDescriptorSets(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 0, 1, &set,
                                            0, NULL);
                    bound = set;
                }
                caster = *d;
                memcpy(caster.view_projection, vk.shadow_light[map], sizeof caster.view_projection);
                caster.sun_shadowed = 0;
                if (!shadow_addressing_on)
                    caster.address = 0;     /* [thread2 weapon-p1] proof: no address bits, shadow.frag wraps */
                push_mesh_draw(&caster, 0);
                vkCmdDrawIndexed(vk.commands,
                                 d->index_count && d->index_count < vk.meshes[d->mesh].index_count
                                     ? d->index_count : vk.meshes[d->mesh].index_count,
                                 1, vk.meshes[d->mesh].first_index,
                                 (int32_t)(d->corners ? d->corners - 1u : vk.meshes[d->mesh].first_corner),
                                 i + 1u);  /* drawcut v4: its slot (its shadow bits there: put_tint) */
            }
        }
        vkCmdEndRenderPass(vk.commands);
        vk.shadow_cleared |= 1u << map;
    }
}

/* This frame's meshes, in the viewport the quads use (the game's screen fitted to the target): first the opaque and
 * alpha-tested ones, then the blended ones over them. A draw without a texture or lightmap still binds a set there (the
 * shader declares the samplers): the first texture's, or the picture's. A draw with two textures mixed has its
 * second where the lightmap goes (set 1) and its third in set 2; a shiny one its environment map and its mask; one
 * multiplied by a third texture alone, that one in set 2. */
/* The frame's meshes: part 0 the opaque ones and then the grass, part 1 the blended ones, part 2 all of them (one
 * pass). The frame's draws are let go after part 1 or 2 (after part 3 when the effect layer follows part 1). */
/* [rexglue-native] 2026-11-09: the scissor a mesh draw asks for (split screen), within the target; the whole target
 * when it asks for none */
static VkRect2D draw_scissor(const struct ngl_vk_mesh_draw *d)
{
    return scissor_within(d->scissor_x, d->scissor_y, d->scissor_width, d->scissor_height);
}

/* [acct2-bro] 2026-11-22 Camo lane: the camo pass over the opaque draw d (ngl_vk.h camo_texture), right after d was
 * drawn in draw_meshes' opaque loop: the pipeline for d's culling (its MSAA twin while the twins are in the
 * pipelines' places), the camo in set 0, its numbers in the push constants after d's matrix (push_mesh_draw has just
 * pushed d's; camo.vert reads the matrix and these), d's own indices and corners. Nothing is drawn for a camo that
 * isn't a 2D texture of this frame's, for numbers that aren't sane (scale above 0 and at most 64, strength above 0)
 * or without the pipeline. Then *pipeline is emptied and set 0 marked unbound, so the next draw binds its own again
 * (the other sets keep theirs: the same layout). */
static void draw_camo(const struct ngl_vk_mesh_draw *d, VkPipeline *pipeline, VkDescriptorSet *bound)
{
    const int k = d->cull == NGL_VK_CULL_CW ? 1 : d->cull == NGL_VK_CULL_CCW ? 2 : 0;
    const VkPipeline camo = vk.msaa_swapped ? vk.camo_msaa_pipeline[k] : vk.camo_pipeline[k];
    float params[8];

    if (d->alpha != NGL_VK_ALPHA_OPAQUE || !d->camo_texture || d->camo_texture > vk.texture_count ||
        vk.textures[d->camo_texture].cube || !camo || !d->mesh || d->mesh > vk.mesh_count)
        return;
    for (int i = 0; i < 8; i++) {   /* finite and in range, or not drawn (no math.h here: NaN fails x == x) */
        const float x = d->camo_params[i];

        if (!(x == x) || x < -1e4f || x > 1e4f)
            return;
        params[i] = x;
    }
    if (!(params[0] > 0.0f) || params[0] > 64.0f || !(params[3] > 0.0f))
        return;
    params[3] = params[3] > 1.0f ? 1.0f : params[3];
    for (int i = 4; i < 7; i++)
        params[i] = params[i] < 1.0f / 255.0f ? 1.0f / 255.0f : params[i] > 1.0f ? 1.0f : params[i];
    params[7] = 0.0f;
    vkCmdBindPipeline(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, camo);
    /* [rexglue-native thread2] 2026-12-01 weapon-p1: none (0), or the old step toward the eye (proof switch) */
    vkCmdSetDepthBias(vk.commands, camo_bias_on ? toward_eye_bias() : 0.0f, 0.0f, 0.0f);
    vkCmdBindDescriptorSets(vk.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 0, 1,
                            &vk.textures[d->camo_texture].set, 0, NULL);
    vkCmdPushConstants(vk.commands, vk.mesh_layout, VK_SHADER_STAGE_VERTEX_BIT, 16 * sizeof(float), sizeof params,
                       params);
    vkCmdDrawIndexed(vk.commands,
                     d->index_count && d->index_count < vk.meshes[d->mesh].index_count
                         ? d->index_count : vk.meshes[d->mesh].index_count,
                     1, vk.meshes[d->mesh].first_index,
                     (int32_t)(d->corners ? d->corners - 1u : vk.meshes[d->mesh].first_corner), 0);
    *pipeline = VK_NULL_HANDLE;
    bound[0] = VK_NULL_HANDLE;
    vk.camo_count++;
}

/* [acct2-bro] 2026-11-28 proven1128 (5): the meshes' viewport for the pass being recorded, set and kept (so a draw
 * of the world can take it with its depth floor, ngl_vk_set_world_depth_floor) */
static void mesh_viewport(const VkViewport *view)
{
    vk.mesh_view = *view;
    vkCmdSetViewport(vk.commands, 0, 1, view);
}

/* [acct2-bro] 2026-11-28 proven1128 (5): the grass is the world's: with a world depth floor it is drawn through the
 * meshes' viewport with that floor, which is then given back (*floor_now, when given, is 0 after); without one,
 * draw_grass alone, as before */
static int draw_grass_floored(float *floor_now)
{
    VkViewport banded = vk.mesh_view;
    int drew;

    if (!(vk.world_floor > 0.0f))
        return draw_grass();
    banded.minDepth = vk.world_floor;
    vkCmdSetViewport(vk.commands, 0, 1, &banded);
    drew = draw_grass();
    vkCmdSetViewport(vk.commands, 0, 1, &vk.mesh_view);
    if (floor_now)
        *floor_now = 0.0f;
    return drew;
}
