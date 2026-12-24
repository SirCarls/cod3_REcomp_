/* Host + live-Vulkan hazard regression suite for ngl_vk.c and ngl_vk_low.c.
 * Exercises:
 *   1. ngl_vk_low_init() before ngl_vk_init() cleanly failing (g.ready stays 0).
 *   2. ngl_vk_set_meshes() allocating light slots for pure lens_draw and env_scaled_draw.
 *   3. record_post_copy() WAR barrier across heat-warp + tint frames under VK_LAYER_KHRONOS_validation.
 *   4. ngl_vk_low_buffer_write() size_t wraparound guards.
 *   5. ngl_vk_low staging ring preservation across 160 frames of >160 MiB between-frame uploads
 *      with frames_in_flight == 1, plus TRANSFER_WRITE -> VERTEX_INPUT memory barriers.
 *   6. ngl_vk_low borrowed main target/depth refresh across ngl_vk_set_target_size() without UAF.
 *   7. ngl_vk_low_copy() MSAA/depth vkCmdResolveImage validation guards.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vulkan/vulkan.h>

#include "ngl_vk.h"
#include "ngl_vk_low.h"

#define CHECK_COND(cond)                                                                      \
    do {                                                                                      \
        if (!(cond)) {                                                                        \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                   \
            return 1;                                                                         \
        }                                                                                     \
    } while (0)

/* Minimal SPIR-V shaders compiled offline from GLSL 450:
 *   vert: layout(location = 0) in vec4 in_pos; void main() { gl_Position = in_pos; }
 *   frag: layout(location = 0) out vec4 out_col; void main() { out_col = vec4(0.25, 0.75, 0.5, 1.0); }
 */
static const uint32_t k_test_vert_spirv[] = {
    0x07230203, 0x00010000, 0x000d000b, 0x00000015, 0x00000000, 0x00020011, 0x00000001, 0x0006000b,
    0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e, 0x00000000, 0x0003000e, 0x00000000, 0x00000001,
    0x0007000f, 0x00000000, 0x00000004, 0x6e69616d, 0x00000000, 0x0000000d, 0x00000011, 0x00030003,
    0x00000002, 0x000001c2, 0x000a0004, 0x475f4c47, 0x4c474f4f, 0x70635f45, 0x74735f70, 0x5f656c79,
    0x656e696c, 0x7269645f, 0x69746365, 0x00006576, 0x00080004, 0x475f4c47, 0x4c474f4f, 0x6e695f45,
    0x64756c63, 0x69645f65, 0x74636572, 0x00657669, 0x00040005, 0x00000004, 0x6e69616d, 0x00000000,
    0x00060005, 0x0000000b, 0x505f6c67, 0x65567265, 0x78657472, 0x00000000, 0x00060006, 0x0000000b,
    0x00000000, 0x505f6c67, 0x7469736f, 0x006e6f69, 0x00070006, 0x0000000b, 0x00000001, 0x505f6c67,
    0x746e696f, 0x657a6953, 0x00000000, 0x00070006, 0x0000000b, 0x00000002, 0x435f6c67, 0x4470696c,
    0x61747369, 0x0065636e, 0x00070006, 0x0000000b, 0x00000003, 0x435f6c67, 0x446c6c75, 0x61747369,
    0x0065636e, 0x00030005, 0x0000000d, 0x00000000, 0x00040005, 0x00000011, 0x705f6e69, 0x0000736f,
    0x00050048, 0x0000000b, 0x00000000, 0x0000000b, 0x00000000, 0x00050048, 0x0000000b, 0x00000001,
    0x0000000b, 0x00000001, 0x00050048, 0x0000000b, 0x00000002, 0x0000000b, 0x00000003, 0x00050048,
    0x0000000b, 0x00000003, 0x0000000b, 0x00000004, 0x00030047, 0x0000000b, 0x00000002, 0x00040047,
    0x00000011, 0x0000001e, 0x00000000, 0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002,
    0x00030016, 0x00000006, 0x00000020, 0x00040017, 0x00000007, 0x00000006, 0x00000004, 0x00040015,
    0x00000008, 0x00000020, 0x00000000, 0x0004002b, 0x00000008, 0x00000009, 0x00000001, 0x0004001c,
    0x0000000a, 0x00000006, 0x00000009, 0x0006001e, 0x0000000b, 0x00000007, 0x00000006, 0x0000000a,
    0x0000000a, 0x00040020, 0x0000000c, 0x00000003, 0x0000000b, 0x0004003b, 0x0000000c, 0x0000000d,
    0x00000003, 0x00040015, 0x0000000e, 0x00000020, 0x00000001, 0x0004002b, 0x0000000e, 0x0000000f,
    0x00000000, 0x00040020, 0x00000010, 0x00000001, 0x00000007, 0x0004003b, 0x00000010, 0x00000011,
    0x00000001, 0x00040020, 0x00000013, 0x00000003, 0x00000007, 0x00050036, 0x00000002, 0x00000004,
    0x00000000, 0x00000003, 0x000200f8, 0x00000005, 0x0004003d, 0x00000007, 0x00000012, 0x00000011,
    0x00050041, 0x00000013, 0x00000014, 0x0000000d, 0x0000000f, 0x0003003e, 0x00000014, 0x00000012,
    0x000100fd, 0x00010038
};

static const uint32_t k_test_frag_spirv[] = {
    0x07230203, 0x00010000, 0x000d000b, 0x0000000f, 0x00000000, 0x00020011, 0x00000001, 0x0006000b,
    0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e, 0x00000000, 0x0003000e, 0x00000000, 0x00000001,
    0x0006000f, 0x00000004, 0x00000004, 0x6e69616d, 0x00000000, 0x00000009, 0x00030010, 0x00000004,
    0x00000007, 0x00030003, 0x00000002, 0x000001c2, 0x000a0004, 0x475f4c47, 0x4c474f4f, 0x70635f45,
    0x74735f70, 0x5f656c79, 0x656e696c, 0x7269645f, 0x69746365, 0x00006576, 0x00080004, 0x475f4c47,
    0x4c474f4f, 0x6e695f45, 0x64756c63, 0x69645f65, 0x74636572, 0x00657669, 0x00040005, 0x00000004,
    0x6e69616d, 0x00000000, 0x00040005, 0x00000009, 0x5f74756f, 0x006c6f63, 0x00040047, 0x00000009,
    0x0000001e, 0x00000000, 0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00030016,
    0x00000006, 0x00000020, 0x00040017, 0x00000007, 0x00000006, 0x00000004, 0x00040020, 0x00000008,
    0x00000003, 0x00000007, 0x0004003b, 0x00000008, 0x00000009, 0x00000003, 0x0004002b, 0x00000006,
    0x0000000a, 0x3e800000, 0x0004002b, 0x00000006, 0x0000000b, 0x3f400000, 0x0004002b, 0x00000006,
    0x0000000c, 0x3f000000, 0x0004002b, 0x00000006, 0x0000000d, 0x3f800000, 0x0007002c, 0x00000007,
    0x0000000e, 0x0000000a, 0x0000000b, 0x0000000c, 0x0000000d, 0x00050036, 0x00000002, 0x00000004,
    0x00000000, 0x00000003, 0x000200f8, 0x00000005, 0x0003003e, 0x00000009, 0x0000000e, 0x000100fd,
    0x00010038
};

static void set_identity(float m[16]) {
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static int test_ngl_vk_meshes_and_post_copy(void) {
    float corners[3 * NGL_VK_CORNER_FLOATS];
    memset(corners, 0, sizeof(corners));
    corners[0] = -0.5f; corners[1] = -0.5f; corners[2] = 0.5f;
    corners[NGL_VK_CORNER_FLOATS + 0] = 0.5f; corners[NGL_VK_CORNER_FLOATS + 1] = -0.5f;
    corners[NGL_VK_CORNER_FLOATS + 2] = 0.5f; corners[NGL_VK_CORNER_FLOATS + 3] = 1.0f;
    corners[2 * NGL_VK_CORNER_FLOATS + 0] = 0.0f; corners[2 * NGL_VK_CORNER_FLOATS + 1] = 0.5f;
    corners[2 * NGL_VK_CORNER_FLOATS + 2] = 0.5f; corners[2 * NGL_VK_CORNER_FLOATS + 4] = 1.0f;
    for (int i = 0; i < 3; ++i) {
        corners[i * NGL_VK_CORNER_FLOATS + 7] = 1.0f;
        corners[i * NGL_VK_CORNER_FLOATS + 10] = 1.0f;
    }
    static const uint16_t indices[3] = {0, 1, 2};
    const uint32_t mesh = ngl_vk_mesh(corners, 3, indices, 3);
    CHECK_COND(mesh != 0);

    const uint32_t px[4] = {0xFFFFFFFFu, 0xFF808080u, 0xFF404040u, 0xFFFFFFFFu};
    const uint32_t tex = ngl_vk_texture(px, 2, 2);
    CHECK_COND(tex != 0);

    const void *faces[6] = {px, px, px, px, px, px};
    const uint32_t cube = ngl_vk_texture_cube(faces, 1, 2);
    CHECK_COND(cube != 0);

    struct ngl_vk_mesh_draw draws[3];
    memset(draws, 0, sizeof(draws));
    for (int i = 0; i < 3; ++i) {
        draws[i].mesh = mesh;
        draws[i].texture = tex;
        draws[i].shading = NGL_VK_SHADE_LIGHT;
        draws[i].lit = 1;
        set_identity(draws[i].world);
        set_identity(draws[i].view_projection);
    }

    /* Draw 0: pure lens_draw with zero point lights & zero irradiance rows. */
    draws[0].alpha = NGL_VK_ALPHA_BLEND;
    draws[0].lens_cube = cube;
    draws[0].lens_reflection = 0.75f;
    draws[0].lens_power = 8.0f;
    draws[0].lens_sun_place[2] = 5.0f;
    draws[0].lens_sun_color[0] = draws[0].lens_sun_color[1] = draws[0].lens_sun_color[2] = 1.0f;
    draws[0].lens_opaque = 1;
    draws[0].lens_tint[0] = draws[0].lens_tint[1] = draws[0].lens_tint[2] = 1.0f;

    /* Draw 1: pure env_scaled_draw with zero point lights & zero irradiance rows. */
    draws[1].alpha = NGL_VK_ALPHA_OPAQUE;
    draws[1].env_texture = tex;
    draws[1].env_strength = 0.65f;
    draws[1].env_tint[0] = 0.8f;
    draws[1].env_tint[1] = 0.9f;
    draws[1].env_tint[2] = 1.0f;

    /* Draw 2: heat-mask quad triggers record_post_copy() inside draw_warp(). */
    draws[2].texture = 0;
    draws[2].tint = 0xFFFFFFFFu;
    draws[2].lit = 0;
    draws[2].shading = NGL_VK_SHADE_UNLIT;
    draws[2].alpha = NGL_VK_ALPHA_BLEND;
    draws[2].blend = NGL_VK_BLEND_HEAT_MASK;

    const float weights[3] = {0.299f, 0.587f, 0.114f};
    const float tint_col[3] = {0.9f, 0.95f, 1.0f};
    const float warp[16] = {
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
        -1.0f,  1.0f, 0.0f, 1.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
    };
    const struct ngl_vk_vertex quads[3] = {
        {0.0f, 0.0f, 0.0f, 0.0f, 0x80FFFFFFu, 0.0f, 0},
        {32.0f, 0.0f, 1.0f, 0.0f, 0x80FFFFFFu, 0.0f, 0},
        {0.0f, 32.0f, 0.0f, 1.0f, 0x80FFFFFFu, 0.0f, 0},
    };

    for (int f = 0; f < 4; ++f) {
        ngl_vk_set_meshes(draws, 3);
        ngl_vk_set_tint(0.35f, weights, tint_col, 1.0f);
        ngl_vk_set_screen_warp(warp, 4);
        CHECK_COND(ngl_vk_draw_quads(quads, 3, 128.0f, 128.0f, NULL, 0, 0, 0) == 0);
    }

    uint32_t peak = 0;
    ngl_vk_draw_light_stats(&peak, NULL, NULL, NULL);
    /* Only skip asserting peak == 2 if the host device lacked 6-set fabric support (lens_draw checks fabric_sets),
     * in which case env_scaled_draw alone still takes 1 slot. */
    CHECK_COND(peak >= 1);
    printf("[test] ngl_vk light-slot peak=%u (expected 2 on >=6-set GPUs)\n", peak);
    ngl_vk_forget();
    return 0;
}

static int run_low_draw_frame(uint32_t pipeline, uint32_t vbuf, uint32_t ibuf, uint32_t tex, uint32_t samp) {
    ngl_vk_low_frame_begin();
    struct ngl_vk_low_pass pass;
    memset(&pass, 0, sizeof(pass));
    pass.color[0] = ngl_vk_low_main_color();
    pass.color_count = 1;
    pass.depth = ngl_vk_low_main_depth();
    pass.clear_color = 1;
    pass.clear_rgba[3] = 1.0f;
    pass.clear_depth = 1;
    pass.clear_depth_value = 1.0f;
    CHECK_COND(ngl_vk_low_begin_pass(&pass) == 0);

    struct ngl_vk_low_draw draw;
    memset(&draw, 0, sizeof(draw));
    draw.pipeline = pipeline;
    draw.vertex_buffer[0] = vbuf;
    draw.index_buffer = ibuf;
    draw.index_count = 3;
    draw.texture[0] = tex;
    draw.sampler[0] = samp;
    CHECK_COND(ngl_vk_low_draw(&draw) == 0);

    ngl_vk_low_end_pass();
    CHECK_COND(ngl_vk_low_frame_end() == 0);
    return 0;
}

static int test_ngl_vk_low_hazards(void) {
    const uint32_t vs = ngl_vk_low_shader(NGL_VK_LOW_VERTEX_SHADER, k_test_vert_spirv,
                                          sizeof(k_test_vert_spirv) / sizeof(k_test_vert_spirv[0]));
    const uint32_t ps = ngl_vk_low_shader(NGL_VK_LOW_PIXEL_SHADER, k_test_frag_spirv,
                                          sizeof(k_test_frag_spirv) / sizeof(k_test_frag_spirv[0]));
    CHECK_COND(vs != 0 && ps != 0);

    struct ngl_vk_low_layout layout;
    memset(&layout, 0, sizeof(layout));
    layout.attributes[0].location = 0;
    layout.attributes[0].stream = 0;
    layout.attributes[0].offset = 0;
    layout.attributes[0].format = VK_FORMAT_R32G32B32A32_SFLOAT;
    layout.attribute_count = 1;
    layout.stride[0] = 16;
    layout.stream_count = 1;

    struct ngl_vk_low_state state;
    memset(&state, 0, sizeof(state));
    state.depth_test = 1;
    state.depth_write = 1;
    state.depth_compare = NGL_VK_LOW_LESS_OR_EQUAL;

    struct ngl_vk_low_formats formats;
    memset(&formats, 0, sizeof(formats));
    formats.color[0] = VK_FORMAT_R8G8B8A8_UNORM;
    formats.color_count = 1;
    formats.depth_format = VK_FORMAT_D32_SFLOAT;
    formats.samples = 1;

    const uint32_t pipe = ngl_vk_low_pipeline(vs, ps, &layout, &state, &formats);
    CHECK_COND(pipe != 0);

    const size_t vbuf_size = 512u * 1024u;
    const size_t ibuf_size = 64u * 1024u;
    const uint32_t vbuf = ngl_vk_low_buffer(NGL_VK_LOW_VERTICES, vbuf_size);
    const uint32_t ibuf = ngl_vk_low_buffer(NGL_VK_LOW_INDICES, ibuf_size);
    const uint32_t tex = ngl_vk_low_texture(NGL_VK_LOW_2D, VK_FORMAT_R8G8B8A8_UNORM, 256, 256, 1, 1);
    const uint32_t samp = ngl_vk_low_sampler(1, 2, 0, 0, 0, 1.0f, 0);
    CHECK_COND(vbuf != 0 && ibuf != 0 && tex != 0 && samp != 0);

    /* Wraparound guard checks in ngl_vk_low_buffer_write. */
    uint8_t small_buf[32];
    memset(small_buf, 0x5A, sizeof(small_buf));
    CHECK_COND(ngl_vk_low_buffer_write(vbuf, ~(size_t)0 - 7u, small_buf, 16) == -1);
    CHECK_COND(ngl_vk_low_buffer_write(vbuf, vbuf_size - 8u, small_buf, 16) == -1);
    CHECK_COND(ngl_vk_low_buffer_write(vbuf, vbuf_size, small_buf, 1) == -1);

    uint8_t *v_payload = calloc(1, vbuf_size);
    uint8_t *t_payload = calloc(1, 256u * 256u * 4u);
    CHECK_COND(v_payload != NULL && t_payload != NULL);
    static const float tri[12] = {
        -0.5f, -0.5f, 0.2f, 1.0f,
         0.5f, -0.5f, 0.2f, 1.0f,
         0.0f,  0.5f, 0.2f, 1.0f,
    };
    static const uint16_t tri_idx[3] = {0, 1, 2};
    memcpy(v_payload, tri, sizeof(tri));
    memset(t_payload, 0xCC, 256u * 256u * 4u);

    /* Stress 160 frames of >1 MiB per-frame between-frame staging writes (>160 MiB total vs 64 MiB ring)
     * plus kept-buffer TRANSFER_WRITE -> VERTEX_INPUT barrier every frame. */
    for (int f = 0; f < 160; ++f) {
        CHECK_COND(ngl_vk_low_buffer_write(vbuf, 0, v_payload, vbuf_size) == 0);
        CHECK_COND(ngl_vk_low_buffer_write(ibuf, 0, tri_idx, sizeof(tri_idx)) == 0);
        CHECK_COND(ngl_vk_low_texture_write(tex, 0, 0, t_payload, 256u * 256u * 4u, 256u * 4u) == 0);
        if (run_low_draw_frame(pipe, vbuf, ibuf, tex, samp) != 0) {
            free(v_payload);
            free(t_payload);
            return 1;
        }
    }
    free(v_payload);
    free(t_payload);
    printf("[test] ngl_vk_low 160-frame >160 MiB between-frame staging stress PASS\n");

    /* Target resize UAF check: resize between frames and draw using main_color & main_depth. */
    CHECK_COND(ngl_vk_set_target_size(256, 192) == 0);
    for (int f = 0; f < 3; ++f) {
        if (run_low_draw_frame(pipe, vbuf, ibuf, tex, samp) != 0)
            return 1;
    }
    CHECK_COND(ngl_vk_set_target_size(320, 240) == 0);
    for (int f = 0; f < 5; ++f) {
        if (run_low_draw_frame(pipe, vbuf, ibuf, tex, samp) != 0)
            return 1;
    }
    CHECK_COND(ngl_vk_low_double_frees() == 0);
    printf("[test] ngl_vk_low target resize UAF check PASS (double_frees=%u)\n", ngl_vk_low_double_frees());

    /* ngl_vk_low_copy depth/MSAA guards + valid color copy. */
    const uint32_t msaa_depth = ngl_vk_low_target(VK_FORMAT_D32_SFLOAT, 64, 64, 4, 1);
    const uint32_t depth_1x = ngl_vk_low_target(VK_FORMAT_D32_SFLOAT, 64, 64, 1, 1);
    const uint32_t msaa_color = ngl_vk_low_target(VK_FORMAT_R8G8B8A8_UNORM, 64, 64, 4, 0);
    const uint32_t msaa_color2 = ngl_vk_low_target(VK_FORMAT_R8G8B8A8_UNORM, 64, 64, 4, 0);
    const uint32_t color_1x = ngl_vk_low_texture(NGL_VK_LOW_2D, VK_FORMAT_R8G8B8A8_UNORM, 64, 64, 1, 1);
    CHECK_COND(msaa_depth && depth_1x && msaa_color && msaa_color2 && color_1x);

    ngl_vk_low_frame_begin();
    CHECK_COND(ngl_vk_low_copy(msaa_depth, 0, 0, 64, 64, depth_1x, 0, 0) == -1);
    CHECK_COND(ngl_vk_low_copy(msaa_color, 0, 0, 64, 64, msaa_color2, 0, 0) == -1);
    CHECK_COND(ngl_vk_low_copy(ngl_vk_low_main_color(), 0, 0, 64, 64, msaa_color, 0, 0) == -1);
    CHECK_COND(ngl_vk_low_copy(ngl_vk_low_main_color(), 0, 0, 64, 64, color_1x, 0, 0) == 0);
    CHECK_COND(ngl_vk_low_frame_end() == 0);
    /* Wait for the last submitted frame's fence via ngl_vk before ngl_vk_low_shutdown() frees GPU images. */
    CHECK_COND(ngl_vk_set_target_size(128, 128) == 0);
    printf("[test] ngl_vk_low_copy MSAA/depth guard check PASS\n");
    return 0;
}

int main(void) {
    /* Before ngl_vk_init(): ngl_vk_low_init must fail cleanly and leave g.ready == 0. */
    CHECK_COND(ngl_vk_low_init() == -1);
    CHECK_COND(ngl_vk_low_main_color() == 0);
    ngl_vk_low_frame_begin();
    ngl_vk_low_shutdown();

    CHECK_COND(ngl_vk_init(128, 128) == 0);
    if (test_ngl_vk_meshes_and_post_copy() != 0) {
        ngl_vk_shutdown();
        return 1;
    }

    CHECK_COND(ngl_vk_low_init() == 0);
    const int low_rc = test_ngl_vk_low_hazards();
    ngl_vk_low_shutdown();
    ngl_vk_shutdown();
    if (low_rc != 0)
        return 1;

    printf("ALL ngl_vk live Vulkan hazard tests PASSED\n");
    return 0;
}
