/* Part of ngl_vk.h: sun shadows, depth of field, tint, film, motion blur, glow, bloom, the extra blend modes and the screen warp. Include ngl_vk.h, not this file (lines 1563-1840 of the one-file header). */
/* The sun's shadow for the next ngl_vk_draw_quads (one frame): light_view_projection takes world space to the light's
 * clip space (Direct3D row vectors, orthographic: x and y -1 to 1 across the map, z 0 nearest the sun to 1), and
 * camera_view_projection is the view_projection of the draws marked sun_shadowed. The shadow casters are drawn into a
 * 2048 x 2048 depth map first. Null for no shadow this frame (sun_shadowed draws are then lit as before). */
void ngl_vk_set_sun_shadow(const float light_view_projection[16], const float camera_view_projection[16]);

/* [rexglue-native thread2] 2026-11-24 split: the sun's shadow for each split-screen view, for the next
 * ngl_vk_draw_quads (one frame). count maps (0 to NGL_VK_SUN_SHADOWS; more are cut to NGL_VK_SUN_SHADOWS), map i
 * through light_view_projection[i] for the draws whose view_projection is camera_view_projection[i] (each as
 * ngl_vk_set_sun_shadow's pair). Each map is its own 2048 x 2048 depth map; a draw picks its map by its shadow_caster
 * and sun_shadowed numbers (ngl_vk_mesh_draw: n is map n - 1). A map whose camera can't be inverted is not set (its
 * draws are lit as with no shadow); the others still are. count 0 or a null array: no shadow this frame.
 * ngl_vk_set_sun_shadow(light, camera) is exactly this with count 1 and that pair as map 0 (either null: count 0).
 * The maps past the ones set cost nothing per frame. */
#define NGL_VK_SUN_SHADOWS 4
#define NGL_VK_SET_SUN_SHADOWS 1   /* [rexglue-native thread2] 2026-11-24: ngl_vk_set_sun_shadows is here (feature test) */
void ngl_vk_set_sun_shadows(uint32_t count, const float light_view_projection[][16],
                            const float camera_view_projection[][16]);

/* Depth of field and blur for the next ngl_vk_draw_quads (one frame; Call of Duty 3's: aiming down the sights, and
 * the whole world blurred behind its menus): after the meshes and before the quads, the picture is mixed with a
 * blurred copy of itself (a quarter of its size, blurred) by the opaque meshes' depth (their clip-space z, 0 near to
 * 1 far): not at all nearer than near_depth, fully from far_depth on, in between by how far along it is, and at least
 * by blanket (0 to 1) everywhere; never where the depth is under keep_depth (a scene drawn in front of the world,
 * squeezed into its nearest depths, stays sharp). With a blanket the blur is wider (two rounds). Only in a frame with
 * meshes. near_depth and far_depth above 1: no depth of field, the blanket alone. [rexglue-native thread2]
 * 2026-11-24 rz: with ngl_vk_set_reversed_depth(1) every depth here is 1 near to 0 far, "under" means nearer (larger)
 * and "no depth of field" is near_depth below 0. */
void ngl_vk_set_depth_of_field(float near_depth, float far_depth, float keep_depth, float blanket);
/* [rexglue-native thread2] 2026-11-24: the menus' blur in split screen. Call of Duty 3's post effect 10 blurs only the
 * view being drawn, one call per view (cod3mp FUN_821627b0: the view's rectangle at [0x82A8C134] + 0x380). Up to
 * NGL_VK_BLANKET_RECTS rectangles, each x0, y0, x1, y1 as fractions of the 16:9 screen (0 to 1 from the top-left), with
 * its own blanket (0 to 1) and darkening of the blurred picture (dims, 1 none; 0 counts as 1). Needs
 * ngl_vk_set_depth_of_field the same frame (its depths and keep depth are used; its blanket is for the whole picture).
 * count 0: none. Kept for one frame, as the depth of field. */
#define NGL_VK_BLANKET_RECTS 4
void ngl_vk_set_blanket_rects(uint32_t count, const float rects[][4], const float amounts[], const float dims[]);

/* [rexglue-native thread2] 2026-12-01 P16 #11: the post effects by split-screen view. ngl_vk_set_post_view(view, rect),
 * view 0 to NGL_VK_POST_VIEWS - 1, makes the next ngl_vk_set_tint, _brightness, _color_lookup, _motion_blur,
 * _afterimage, _film and _film_tweak calls that view's own, drawn only inside rect (x0, y0, x1, y1, fractions of the
 * meshes' viewport from its top-left, as ngl_vk_set_blanket_rects'); view -1 or a null rect goes back to the whole
 * picture. Once a view is given in a frame, the tint pass draws each given view's numbers under its scissor and no
 * whole-picture numbers (a view given nothing is left as drawn). For one frame, like the effects. The color look-up's
 * table stays one for the frame. The afterimage's inset is still measured from the whole picture's edges. */
#define NGL_VK_POST_VIEWS 4
void ngl_vk_set_post_view(int view, const float rect[4]);

/* [acct2-bro] 2026-11-13 rn64a: the same for one frame, mixed in two bands as Call of Duty 3's own shader does it
 * (its pixel shader 257C1107399A3162): the picture stays sharp between near_depth and far_depth and is blurred
 * outside them, by scale times how far the depth lies outside (so all of it from 1 / scale of the depth range on);
 * where the depth is under front_depth the amount is front_amount (0 to 1) instead. keep_depth and blanket as above.
 * scale must be above 0. The blurred copy is that game's as well then (rn64c): the quarter-size picture blurred once
 * with 13 taps (the texels where |x| + |y| <= 2, weighted exp(-(x^2 + y^2) / 2) over their sum), unless a blanket
 * asks for the wider blur. NGL_VK_DOF_BANDS says the header has it. */
#define NGL_VK_DOF_BANDS 1
void ngl_vk_set_depth_of_field_bands(float near_depth, float far_depth, float keep_depth, float blanket, float scale,
                                     float front_depth, float front_amount);

/* A color tint for the next ngl_vk_draw_quads (one frame; Call of Duty 3's post effect 1): after the meshes and the depth
 * of field, before the quads, each pixel moves toward its brightness (its red, green and blue times weights, summed)
 * times color, by amount; not where the opaque depth is under keep_depth (as ngl_vk_set_depth_of_field). Only in a
 * frame with meshes. */
void ngl_vk_set_tint(float amount, const float weights[3], const float color[3], float keep_depth);

/* A color look-up for the next ngl_vk_draw_quads (one frame; Call of Duty 3's post effect 3, shader_8B289D78B550EBBD):
 * in the tint's pass, after the brightness, each pixel's red and green taken from the table texture at (red, green)
 * and its blue at (blue, red), alpha kept; not where the opaque depth is under keep_depth (as ngl_vk_set_tint).
 * table: from ngl_vk_texture. Only in a frame with meshes. */
void ngl_vk_set_color_lookup(uint32_t table, float keep_depth);

/* A brightness for the next ngl_vk_draw_quads (one frame; Call of Duty 3's post effect 2, its pixel shader
 * shader_377AC015A488B262: (color x brightness) to the power, alpha kept), in the tint's pass, after the tint; not where
 * the opaque depth is under keep_depth (as ngl_vk_set_tint). Only in a frame with meshes. */
void ngl_vk_set_brightness(float brightness, float power, float keep_depth);

/* [waw-decomp] 2026-11-11: a film tweak for the next ngl_vk_draw_quads (one frame; Call of Duty 4's and World at War's
 * film, their PC copies' postfx_color.hlsl): in the tint's pass, in place of the tint, the brightness and the color
 * look-up, each pixel's brightness lum (its red, green and blue times 0.299, 0.587 and 0.114, summed) gives
 * bias + (base + delta x lum) x (color x bias[3] + lum) for red, green and blue, alpha kept; not where the opaque
 * depth is under keep_depth (as ngl_vk_set_tint). bias, base and delta are the game's colorBias, colorTintBase and
 * colorTintDelta as they are. Only in a frame with meshes. */
void ngl_vk_set_film_tweak(const float bias[4], const float base[3], const float delta[3], float keep_depth);

/* The color the 3D picture starts from, red, green and blue from 0 to 1 (a scene's clear color), for the frames drawn
 * after this; black until set. */
void ngl_vk_set_clear_color(const float rgb[3]);

/* A motion blur for the next ngl_vk_draw_quads (one frame; Call of Duty 3's post effect 4, its pixel shader
 * shader_1A3598F9A2CE3A59: this frame x (1 - amount) + the last frame's picture x amount). [rexglue-native] 2026-11-10
 * rn41g: a draw of its own with the tint's pipeline after the tint's, over the whole 3D, the scenes in front included
 * (the game's concussion blurs its gun), before post effect 7; keep_depth: the tint pass's (as ngl_vk_set_tint's). The
 * last frame's picture is the whole one, quads included, kept after them (the game's compass trails in a concussion),
 * and only in frames with a motion blur, so the first frame of one blends nothing. Only in a frame with meshes. */
void ngl_vk_set_motion_blur(float amount, float keep_depth);

/* [rexglue-native] 2026-11-11 rn47g: Call of Duty 3's post effect 4 as the game draws it, for the next
 * ngl_vk_draw_quads (one frame; in place of ngl_vk_set_motion_blur, which blends the last finished frame instead): an
 * afterimage that streams outward. ngl_vk keeps a picture of its own for it, from one call's frame to the next's,
 * however many frames lie between (the game's kept picture is as old; the very first time it starts as this frame's).
 * Two draws with the tint's pipeline after the tint's and the sky glow, before post effect 7 and the quads, over the
 * whole 3D, the scenes in front included, as the game's pixel shader does it (ps_3_0, out = fac1 x Diffuse_Map + fac2
 * x Diffuse2_Map with fac1 = (1 - share) and fac2 = share):
 *   kept  = (1 - share) x the picture so far + share x kept, both read `inset` of the picture's width and height in
 *           from every edge (so the kept picture grows outward a little each frame);
 *   shown = (1 - share) x the picture so far + share x kept.
 * keep_depth: the tint pass's (as ngl_vk_set_tint's; the afterimage itself keeps nothing out). share 0 or less: none.
 * Only in a frame with meshes. A caller that never calls this gets what it got before. */
void ngl_vk_set_afterimage(float share, float inset, float keep_depth);

/* [rexglue-native] 2026-11-11 rn48b: the afterimage's kept picture (ngl_vk_set_afterimage) at a quarter of the picture's width and height
 * (on), as Call of Duty 3 keeps it (320 x 180 for its 1280 x 720): the first draw's picture shrunk to that and
 * stretched back, both filtered (rn48c), so its trails are as soft as the game's; or at full size (off, the default,
 * as before). Stays as set until changed. */
void ngl_vk_set_afterimage_small(int on);

/* [rexglue-native] 2026-11-11 rn47i: for the next ngl_vk_draw_quads (one frame): its first vertex_count vertices (whole
 * triangles; any number at or above the quads' count: all of them) are drawn before the afterimage's and post effect
 * 7's draws instead of after them, in a frame that has one of the two (in any other frame this changes nothing). Call
 * of Duty 3 asks for its post effects after it has drawn everything its list holds, the HUD included (rn47h: no draw
 * of the game's follows them), so a concussion smears and doubles its compass and crosshair, and its hurt screen's
 * dark red lies under the concussion's gray, not over it. The rest of the quads are drawn after, as before. */
void ngl_vk_set_quads_under_effects(uint32_t vertex_count);

/* [rexglue-native] 2026-11-11 rn47n: the last finished frame as a quad's texture. Call of Duty 3 draws its screen
 * back over itself in a concussion: a whole-screen quad whose texture is the screen buffer shown last (its two screen
 * textures take turns), a little to the side, blended by a share that fades: an echo of the last picture, HUD and
 * all, fed back frame after frame. ngl_vk_keep_last_frame() asks that this frame's finished picture (the quads
 * included) be kept for the next frame, and returns 1 when the last frame's is held now: then a quad of the next
 * ngl_vk_draw_quads may name NGL_VK_LAST_FRAME as its texture (the whole target, 0..1 across it; alpha taken as its
 * `textured` says). When it returns 0 (the frame before was not kept) such a quad would get the frame's picture
 * instead: leave it out. One frame; a caller that never calls this gets what it got before. */
#define NGL_VK_LAST_FRAME 0xFFFFFFFFu
int ngl_vk_keep_last_frame(void);

/* [rexglue-native] 2026-11-11 rn47o: this frame's picture so far as a quad's texture: a quad of ngl_vk_draw_quads that
 * names NGL_VK_THIS_FRAME is drawn with the target as it stands when the quad's turn comes (the 3D, the post effects
 * and the quads before it), the whole target, 0..1 across it. Call of Duty 3's concussion quad is this, not the last
 * frame (rn47n): the game copies its screen into a texture at the end of every scene and the quad, in a later scene
 * of the same frame, reads that copy. ngl_vk copies the target for it when it meets the quad (one copy a run of such
 * quads). Only in a frame with meshes; in any other frame the quad gets the frame's picture, as an unknown number
 * does. */
#define NGL_VK_THIS_FRAME 0xFFFFFFFEu

/* [rexglue-native] 2026-11-10 rn41b: the blur, grain and gray of a concussion for the next ngl_vk_draw_quads (one
 * frame; Call of Duty 3's post effect 7, drawn by the game as two passes over its screen copy after its other post
 * effects: pixel shaders 470878A4FB9D8A6F and D7B45AAE96CFCD55), a draw of its own with the tint's pipeline after the
 * motion blur's, over the whole 3D, the scenes in front included (the game's concussion blurs its gun; its crosshair
 * stays sharp, so the quads come after). First: five
 * taps of the picture at hashed places up to first[0] / 2 apart (in picture widths and heights), each mixed with a
 * hashed grain by first[1], averaged, then moved by first[2] toward the brightness of (that x scale) times gray;
 * first[3] is its time (the hashes' seed). Then that mixed with itself at a place moved by move (wrapped), by
 * moved_share. keep_depth: the tint pass's (as ngl_vk_set_tint's; post effect 7 itself keeps nothing out). scale 0:
 * none. Only in a frame with meshes and the tint pass. */
void ngl_vk_set_film(const float first[4], const float gray[3], float scale, const float move[2], float moved_share,
                     float keep_depth);

/* [rexglue-native] 2026-11-10: the sky's glow for the next ngl_vk_draw_quads (one frame; Call of Duty 3 draws it every
 * frame after its tint: its sky bleeds light over the roofs and trees before it). The picture where nothing is drawn
 * (the opaque depth at its far end) shrunk to 256 x 256 with everything else black, blurred `passes` times (at most
 * 8; pass k: the mean of the four taps that lie inside, times gain, taps in a plus k x tap of the small target's
 * pixels from the middle), then added over the game's screen times strength; after the tint's draw, before the motion
 * blur, post effect 7 and the quads. lean (0..1) moves each blur's taps from the plus onto the line from the pixel to
 * `toward` (a point in the screen's 0..1, x across, y down; it may lie outside): 0, 1, 4 and 8 times k x tap / 256 of
 * the way there (the game's shafts of light toward the sun). tap 0: no blur (the sky alone, softened by its small
 * size).
 * strength 0 or less: none. Only in a frame with meshes. */
void ngl_vk_set_glow(float tap, float gain, uint32_t passes, float strength, float lean, const float toward[2]);

/* [rexglue-native thread2 ssview] 2026-12-08: the sky glow by split-screen view, for the same frame as ngl_vk_set_glow
 * (call it after that; its tap, gain, passes and strength are every view's). count views (at most NGL_VK_GLOW_VIEWS;
 * more are ignored), each a rectangle (x0, y0, x1, y1, fractions of the meshes' viewport from its top-left, as
 * ngl_vk_set_post_view's), its lean (as ngl_vk_set_glow's) and its point (in that view's 0..1). Each view's glow is
 * made from its own rectangle of the picture alone, blurred in the whole small target with its own lean, and added over
 * its rectangle alone, view after view (as Call of Duty 3's split screen draws one glow node per view); no glow is
 * added outside the views. count 0 (or never called): one glow for the whole picture, as before. One frame only. */
#define NGL_VK_GLOW_VIEWS 4
void ngl_vk_set_glow_views(uint32_t count, const float rects[][4], const float leans[], const float toward[][2]);

/* [cod2-native] 2026-11-24: the IW engine's bloom (Call of Duty 2's r_glow; World at War and Call of Duty 4 have the
 * same passes) for the next ngl_vk_draw_quads (one frame), drawn where ngl_vk_set_glow's sky glow is and in its place
 * (it uses the sky glow's two small targets and its adding; a frame has one or the other). As the game draws it:
 * glow_setup (the picture shrunk into a small target, each tap kept where its brightness reaches setup[0], as
 * 1 + (rgb - 1) x setup[1], where something is drawn, the four averaged, then drawn toward their grey by setup[3]),
 * then `blurs` passes of filter_symmetric (at most 4; pass k: taps[32k .. 32k + 31], eight tap pairs as the game's
 * pixel constants c8-c15 hold them: x, y their place in the small target's 0..1, z unused, w the weight, each pair
 * at plus and minus its place; weight 0: none), then glow_apply_bloom: the last blur added over the game's screen
 * times intensity. intensity 0 or less: none. Only in a frame with meshes.
 * sky_bleed (g4): glow_apply_sky_bleed's strength: the screen drawn toward the sky's color where the blurred sky share
 * reaches it, by saturate(2 x share) x sky_bleed (the sky color here is the picture's own sky, blurred by the same
 * passes, not the game's sky cube); 0: none. Either may be 0. */
void ngl_vk_set_bloom(const float setup[4], const float *taps, uint32_t blurs, float intensity, float sky_bleed);

/* [rexglue-native-fx] 2026-11-11 fx1: Call of Duty 3's heat haze (its "cdheathaze": the picture shimmers over fires,
 * engines and gun barrels). A blended mesh draw (NGL_VK_ALPHA_BLEND, effect_layer 1) whose `blend` is
 * NGL_VK_BLEND_HEAT_MASK is drawn into the effect layer's heat mask instead of the picture (built up as "over" builds
 * alpha; left out where there is no effect layer); the screen warp then shows where that mask lies. Kept apart from the
 * NGL_VK_BLEND_* list's numbers. */
#define NGL_VK_BLEND_HEAT_MASK 16u                          /* [rexglue-native-fx] 2026-11-11 fx1 */
/* [clock-effects-audit] 2026-12-22: the same, but the mask grows by the draw's alpha times itself (at most to 1), as a
 * strip blended "source alpha, one" into the picture's alpha alone does (Call of Duty 3's tracers: the air shimmers
 * round the bullet). Drawn in the order given among the other mask draws. */
#define NGL_VK_BLEND_HEAT_MASK_ADD 29u
/* [rexglue-native stlo 2026-11-16] Call of Duty 3's scene decal list (scene +0x34C: the surfaces that lie on others, as
 * Saint-Lo's papers on a crate and the barbed wire along its hedges). A blended mesh draw (NGL_VK_ALPHA_BLEND) whose
 * `blend` is NGL_VK_BLEND_DECAL is drawn in the blended part in the order given, as the game's scene render draws
 * that list: not blended (cut out where decal_alpha is NGL_VK_ALPHA_TEST), not writing depth, pulled toward the eye
 * (the decal depth bias, NGL_VK_DECAL_DEPTH_BIAS below), writing red, green and blue only. Kept apart from the
 * NGL_VK_BLEND_* list's numbers. */
#define NGL_VK_BLEND_DECAL 17u
/* [rexglue-native stlo 2026-11-16] A blended mesh draw whose `blend` is NGL_VK_BLEND_DECAL_ALPHA is blended as NGL_VK_BLEND_ALPHA, red,
 * green and blue only, not writing depth and pulled toward the eye as NGL_VK_BLEND_DECAL: the scene decal list's
 * blended surfaces (SRC_ALPHA / 1-SRC_ALPHA at their game draws: wall blasts, scorch marks, craters), which lie on
 * another surface. Without its pipeline, as NGL_VK_BLEND_ALPHA. */
#define NGL_VK_BLEND_DECAL_ALPHA 18u
/* [rexglue-native stlo 2026-11-17] A blended mesh draw whose `blend` is NGL_VK_BLEND_DECAL_DEPTH is drawn as NGL_VK_BLEND_DECAL (in
 * the blended part in the order given, not blended, cut out where decal_alpha is NGL_VK_ALPHA_TEST, red, green and blue
 * only, with the decal depth bias) but writing depth: the scene decal list's surfaces whose game pass writes depth
 * (Call of Duty 3's RB_DEPTHCONTROL 0x766 at their draws: Saint-Lo's barbed wire strands, bushline and camo net).
 * Without its pipeline, as NGL_VK_BLEND_DECAL. */
#define NGL_VK_BLEND_DECAL_DEPTH 19u
/* [acct2-bro] 2026-11-22 SP lane, defect E: a blended mesh draw whose `blend` is NGL_VK_BLEND_PREMULTIPLIED goes onto
 * what's behind it as color + behind x (1 - alpha): its color not times its alpha (the game's ONE / INV_SRC_ALPHA,
 * RB_BLENDCONTROL0's color part 0x0701, as Call of Duty 3 draws its scopes' glass), not writing depth, in the blended
 * part in the order given. Without its pipeline, as NGL_VK_BLEND_ALPHA. */
#define NGL_VK_BLEND_PREMULTIPLIED 20u
/* [rexglue-native thread2 helper impactmark] 2026-12-07: a blended mesh draw whose `blend` is
 * NGL_VK_BLEND_MARK goes onto what's behind it by its alpha (color x alpha + behind x (1 - alpha)), red, green and blue
 * only, not writing depth, with no depth bias and both faces, in the blended part in the order given: Call of Duty 3's
 * bullet impact marks (cdDynamicDecal's Render 0x820D6928 sets SRCALPHA / INVSRCALPHA, ZWRITEENABLE 0,
 * COLORWRITEENABLE 7, DEPTHBIAS and SLOPESCALEDEPTHBIAS -0.0 (0x8207C664, no offset), CULLMODE none). Without its
 * pipeline, as NGL_VK_BLEND_ALPHA. */
#define NGL_VK_BLEND_MARK 21u
/* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 5: a blended mesh draw whose `blend` is
 * NGL_VK_BLEND_PRODUCT goes onto what's behind it as behind x color, red, green and blue (and alpha: behind's x the
 * draw's), with nothing added: Direct3D's SRCBLEND ZERO, DESTBLEND SRC_COLOR, BLENDOP ADD, as Call of Duty 3's
 * cdWheelMark (0x820D4F70) sets it. Not writing depth, no depth bias, both faces, in the blended part in the order
 * given. Unlike NGL_VK_BLEND_MULTIPLY (behind x color + behind x (1 - alpha), pulled toward the eye) it is the plain
 * product whatever the alpha. No existing caller asks for it. Without its pipeline such a draw is not drawn (never
 * drawn another way). */
#define NGL_VK_BLEND_PRODUCT 22u
/* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 8: a blended mesh draw whose `blend` is
 * NGL_VK_BLEND_ALPHA_DEPTH goes onto what's behind it by its alpha (color x alpha + behind x (1 - alpha); alpha:
 * alpha x alpha + behind's x (1 - alpha), Direct3D's same factors on the alpha), every channel, and WRITES DEPTH,
 * tested as the opaque meshes are (the scene's test), no depth bias, in the blended part in the order given: Call of
 * Duty 3's cdWater (Render 0x820E25B8) drawn in an opaque list whose depth write is on (the scene's +0x3D4), so what
 * is drawn after it under its surface is hidden as in the game. Faces culled as `blended_cull` says. No other caller
 * asks for it. Without its pipeline such a draw is not drawn (never drawn another way). */
#define NGL_VK_BLEND_ALPHA_DEPTH 23u
/* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 9: Call of Duty 3's cdSimpleAlpha (Render 0x820D5CB8)
 * passes, blended draws (alpha NGL_VK_ALPHA_BLEND) drawn in the blended part in the order given, faces culled as
 * `blended_cull` says, no depth bias. No other caller asks for them; without its pipeline such a draw is not drawn
 * (never drawn another way).
 *   NGL_VK_BLEND_DEPTH_ONLY: no color written at all, depth written with the opaque meshes' test (the pre-pass:
 *     ZWRITEENABLE 1, COLORWRITEENABLE 0, blending off, its alpha test kept: alpha_test_func).
 *   NGL_VK_BLEND_ALPHA_BEHIND, NGL_VK_BLEND_ADD_BEHIND, NGL_VK_BLEND_SUBTRACT_BEHIND: blended as NGL_VK_BLEND_ALPHA,
 *     _ADD and _SUBTRACT, no depth written, red, green and blue only, and the depth test the OPPOSITE of the meshes':
 *     farther or level passes (the main pass after the pre-pass: ZFUNC 3, LESSEQUAL, set raw at 0x820D6138 on the
 *     console's reversed depth, COLORWRITEENABLE 7).
 *   NGL_VK_BLEND_OPAQUE_DEPTH: not blended (the color replaces what's behind), every channel, depth written with the
 *     meshes' test: an opaque pass drawn in the blended part at its place in the order (mode 3 in the blended list:
 *     blending off, ZWRITEENABLE 1, its alpha test kept). */
#define NGL_VK_BLEND_DEPTH_ONLY 24u
#define NGL_VK_BLEND_ALPHA_BEHIND 25u
#define NGL_VK_BLEND_ADD_BEHIND 26u
#define NGL_VK_BLEND_SUBTRACT_BEHIND 27u
#define NGL_VK_BLEND_OPAQUE_DEPTH 28u
/* [rexglue-native stlo 2026-11-17] The depth bias of the NGL_VK_BLEND_DECAL, _DECAL_ALPHA and _DECAL_DEPTH draws, as Vulkan's (the constant in
 * steps of the depth format, the slope as Direct3D 9's SlopeScaleDepthBias), set as their pipelines are bound. 0 and 0
 * until set. [rexglue-native thread2] 2026-11-24 rz: in the caller's depth convention: toward the eye is negative in
 * standard Z, positive with ngl_vk_set_reversed_depth(1). */
#define NGL_VK_DECAL_DEPTH_BIAS 1
void ngl_vk_set_decal_depth_bias(float constant_factor, float slope_factor);
/* [rexglue-native-fx] 2026-11-11 fx1; [rexglue-native thread2] 2026-12-01 P16 #6: room for one strip a split-screen
 * view (the game's 2176 corners each, four views, three joins of two corners between them; was 4096) */
#define NGL_VK_WARP_MOST_CORNERS 8712u
/* [rexglue-native-fx] 2026-11-11 fx1: the screen warp for the next ngl_vk_draw_quads: one triangle strip of `count`
 * corners (at most NGL_VK_WARP_MOST_CORNERS; past that it is dropped), four floats each: where the corner goes on the
 * game's screen (x, y from -1 to 1, y down) and where it reads the picture (u, v from 0 to 1 across the game's screen).
 * After the effect layer is back over the picture, the picture is copied and drawn back through the strip, blended by
 * the heat mask. A frame without a draw into that mask (NGL_VK_BLEND_HEAT_MASK, NGL_VK_BLEND_HEAT_MASK_ADD) draws no
 * warp. */
void ngl_vk_set_screen_warp(const float *corners, uint32_t count);  /* [rexglue-native-fx] 2026-11-11 fx1 */

