/* Part of ngl_vk.cpp (included there, in order; lines 11295-11512 of the one-file version): settings of the post effects (tint, film, motion blur, afterimage). */

/* The tint's push constants with nothing to do: no amount, brightness 1, power 1. */
static void reset_tint(void)
{
    memset(vk.tint, 0, sizeof vk.tint);
    vk.tint[8] = 1.0f;
    vk.tint[9] = 1.0f;
}

/* [rexglue-native thread2] 2026-12-01 P16 #11: the numbers a post setter writes: the view's given by
 * ngl_vk_set_post_view, or the whole picture's (reset at the frame's first) */
static float *post_numbers(void)
{
    if (vk.post_view_plus1 > 0) {
        vk.tint_on = 1;
        return vk.post_view_tint[vk.post_view_plus1 - 1];
    }
    if (!vk.tint_on)
        reset_tint();
    vk.tint_on = 1;
    return vk.tint;
}

void ngl_vk_set_post_view(int view, const float rect[4])
{
    float *t;

    if (view < 0 || view >= NGL_VK_POST_VIEWS || !rect) {
        vk.post_view_plus1 = 0;
        return;
    }
    for (int k = 0; k < 4; k++) {
        float v = rect[k] == rect[k] ? rect[k] : 0.0f;  /* NaN: 0 */
        vk.post_view_rect[view][k] = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
    }
    if (!(vk.post_view_mask & (1u << view))) {     /* the view's first this frame: nothing to do yet */
        t = vk.post_view_tint[view];
        memset(t, 0, sizeof vk.post_view_tint[view]);
        t[8] = 1.0f;
        t[9] = 1.0f;
        vk.post_view_after[view][0] = vk.post_view_after[view][1] = 0.0f;
        vk.post_view_mask |= 1u << view;
    }
    vk.post_view_plus1 = view + 1;
}

/* The scissor of a view's rectangle (fractions of the meshes' viewport `view`), as the blanket rectangles'; 0 when it
 * covers less than a pixel */
static int post_view_scissor(const VkViewport *view, const float r[4], VkRect2D *part)
{
    float x0 = view->x + r[0] * view->width, y0 = view->y + r[1] * view->height;
    float x1 = view->x + r[2] * view->width, y1 = view->y + r[3] * view->height;

    x0 = x0 < 0.0f ? 0.0f : x0;
    y0 = y0 < 0.0f ? 0.0f : y0;
    x1 = x1 > (float)vk.width ? (float)vk.width : x1;
    y1 = y1 > (float)vk.height ? (float)vk.height : y1;
    if (x1 - x0 < 1.0f || y1 - y0 < 1.0f)
        return 0;
    part->offset.x = (int32_t)(x0 + 0.5f);
    part->offset.y = (int32_t)(y0 + 0.5f);
    part->extent.width = (uint32_t)(x1 + 0.5f) - (uint32_t)part->offset.x;
    part->extent.height = (uint32_t)(y1 + 0.5f) - (uint32_t)part->offset.y;
    return 1;
}

/* Each view's three sets of numbers from its own, as the whole picture's are made in draw: the tint's draw (no motion
 * blur, no film), the motion blur's and post effect 7's (the tint pass's neutral numbers and their own) */
static void post_view_numbers(const float *t, int history, int reversed, float tint_out[32], float motion_out[32],
                              float film_out[32], int lookup)
{
    memcpy(tint_out, t, 32 * sizeof(float));
    memset(film_out, 0, 32 * sizeof(float));
    film_out[7] = reversed ? 2.0f : -1.0f;
    film_out[8] = 1.0f;
    film_out[9] = 1.0f;
    memcpy(film_out + 12, t + 12, 12 * sizeof(float));
    memcpy(motion_out, film_out, 32 * sizeof(float));
    motion_out[10] = history ? t[10] : 0.0f;
    motion_out[20] = 0.0f;
    tint_out[10] = 0.0f;
    tint_out[20] = 0.0f;
    if (!lookup)
        tint_out[11] = 0.0f;
}

static float clear_color[3];    /* ngl_vk_set_clear_color's; black until set */

void ngl_vk_set_clear_color(const float rgb[3])
{
    for (int i = 0; i < 3; i++)
        clear_color[i] = rgb && rgb[i] > 0.0f ? (rgb[i] < 1.0f ? rgb[i] : 1.0f) : 0.0f;
}

void ngl_vk_set_brightness(float brightness, float power, float keep_depth)
{
    float *t = post_numbers();     /* [P16 #11] */

    t[7] = keep_depth;
    t[8] = brightness;
    t[9] = power;
}

void ngl_vk_set_motion_blur(float amount, float keep_depth)
{
    float *t = post_numbers();     /* [P16 #11] */

    vk.motion_on = 1;
    t[7] = keep_depth;
    t[10] = amount;
}

void ngl_vk_set_color_lookup(uint32_t table, float keep_depth)
{
    float *t = post_numbers();     /* [P16 #11] */

    t[7] = keep_depth;
    t[11] = 1.0f;
    vk.lookup_table = table;
}

/* [rexglue-native] 2026-11-10 rn41b: post effect 7, drawn after the quads with the tint's pipeline (draw: film; tint.frag
 * film_at, main) */
void ngl_vk_set_film(const float first[4], const float gray[3], float scale, const float move[2], float moved_share,
                     float keep_depth)
{
    float *t;

    if (!first || !gray || !move || !(scale > 0.0f))
        return;
    t = post_numbers();     /* [P16 #11] */
    t[7] = keep_depth;
    for (int i = 0; i < 4; i++)
        t[12 + i] = first[i];
    for (int i = 0; i < 3; i++)
        t[16 + i] = gray[i];
    t[19] = 1.0f;
    t[20] = scale;
    t[21] = move[0];
    t[22] = move[1];
    t[23] = moved_share;
}

/* post_history holds the last frame (nothing in the first one, or when the last one kept none) */
static bool last_frame_is_kept(void)
{
    return vk.history_frame && vk.history_frame == renderer.commands.frames_submitted();
}

/* [rexglue-native] 2026-11-11 rn47n: the last finished frame for this frame's quads (NGL_VK_LAST_FRAME), and this
 * frame's kept for the next (draw: after the quads, record_history_copy, as the motion blur keeps it) */
int ngl_vk_keep_last_frame(void)
{
    if (!renderer.gpu.device() || !vk.post_history_set)
        return 0;
    vk.keep_frame = 1;
    return last_frame_is_kept();
}

/* [rexglue-native] 2026-11-11 rn47i: this frame's quads, or the first of them, under the afterimage and post effect
 * 7 (draw: under) */
void ngl_vk_set_quads_under_effects(uint32_t vertex_count)
{
    renderer.quads.put_under_effects(vertex_count);
}

/* [rexglue-native] 2026-11-11 rn47g: post effect 4 as the game draws it (draw: after; tint.frag main) */
void ngl_vk_set_afterimage(float share, float inset, float keep_depth)
{
    float *t;

    if (!(share > 0.0f))
        return;
    t = post_numbers();     /* [P16 #11] */
    t[7] = keep_depth;
    vk.after_on = 1;
    if (vk.post_view_plus1 > 0) {
        vk.post_view_after[vk.post_view_plus1 - 1][0] = share < 1.0f ? share : 1.0f;
        vk.post_view_after[vk.post_view_plus1 - 1][1] = inset > 0.0f ? (inset < 0.45f ? inset : 0.45f) : 0.0f;
        return;
    }
    vk.after_share = share < 1.0f ? share : 1.0f;
    vk.after_inset = inset > 0.0f ? (inset < 0.45f ? inset : 0.45f) : 0.0f;
}

/* [rexglue-native] 2026-11-11 rn48b: the afterimage's kept picture at a quarter size (as the game's) or full size */
void ngl_vk_set_afterimage_small(int on)
{
    vk.after_small_on = on != 0;
}

void ngl_vk_set_tint(float amount, const float weights[3], const float color[3], float keep_depth)
{
    float *t = post_numbers();     /* [P16 #11] */

    t[0] = weights[0];
    t[1] = weights[1];
    t[2] = weights[2];
    t[3] = amount;
    t[4] = color[0];
    t[5] = color[1];
    t[6] = color[2];
    t[7] = keep_depth;
}

/* [waw-decomp] 2026-11-11: Call of Duty 4's and World at War's film tweak, in the tint's own draw in place of its tint,
 * brightness and color look-up (tint.frag toned_at): the bias where the weights and the amount are, the base where the
 * color is, the delta and the "on" in tint.frag's tweak */
void ngl_vk_set_film_tweak(const float bias[4], const float base[3], const float delta[3], float keep_depth)
{
    float *t;

    if (!bias || !base || !delta)
        return;
    t = post_numbers();     /* [P16 #11] */
    for (int i = 0; i < 4; i++)
        t[i] = bias[i];
    for (int i = 0; i < 3; i++) {
        t[4 + i] = base[i];
        t[28 + i] = delta[i];
    }
    t[7] = keep_depth;
    t[31] = 1.0f;
}
