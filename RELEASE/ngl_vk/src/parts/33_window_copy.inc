/* Part of ngl_vk.cpp (included there, in order; lines 9357-10061 of the one-file version): what a game chooses for the
 * way its picture is shown in its window. The copy into the window is the class WindowCopy (../window/window_copy.h)
 * since step 6, with a class for each of these choices. */

/* The fit and the scaling (window/window_fit.h), as ngl_vk.h offers them. */
void ngl_vk_set_window_scaling(int scaling) { renderer.window_fit.choose_scaling(scaling); }
void ngl_vk_set_window_fit(int fit) { renderer.window_fit.choose(fit); }
int ngl_vk_window_fit(void) { return renderer.window_fit.in_effect(); }

static void give_place(const VkRect2D &place, int32_t *x, int32_t *y, uint32_t *w, uint32_t *h)
{
    *x = place.offset.x;
    *y = place.offset.y;
    *w = place.extent.width;
    *h = place.extent.height;
}

void ngl_vk_fit_rect(int fit, uint32_t src_w, uint32_t src_h, uint32_t out_w, uint32_t out_h, int32_t *x,
                     int32_t *y, uint32_t *w, uint32_t *h)
{
    give_place(WindowFit::place(fit, { src_w, src_h }, { out_w, out_h }), x, y, w, h);
}

void ngl_vk_window_rect(uint32_t src_w, uint32_t src_h, uint32_t out_w, uint32_t out_h, int32_t *x, int32_t *y,
                        uint32_t *w, uint32_t *h)
{
    give_place(renderer.window_fit.place_in_use({ src_w, src_h }, { out_w, out_h }), x, y, w, h);
}

/* The color table the picture is shown through (window/window_color_table.h). [acct2-ocr] 2026-11-13 */
void ngl_vk_set_window_table(const uint32_t *table) { renderer.window_color_table.set(table); }

/* AMD FidelityFX CAS's and FSR 1's settings (window/window_sharpening.h). [acct2-fh] 2026-11-14 */
void ngl_vk_set_window_sharpness(float cas_sharpness, float fsr_sharpness_reduction, int fsr_passes)
{
    renderer.window_sharpening.set(cas_sharpness, fsr_sharpness_reduction, fsr_passes);
}

/* What the game draws over it itself (window/window_overlay.h). [rexglue-native thread2] 2026-12-01 winfit */
void ngl_vk_set_window_overlay(ngl_vk_window_overlay_fn fn, void *user) { renderer.window_overlay.set(fn, user); }

/* The shown picture read back (window/window_readback.h). [rexglue-native thread2] 2026-12-01 winfit round 3 */
void ngl_vk_set_window_readback(int on)
{
    if (renderer.window_readback.turn(on != 0))
        renderer.swapchain.make_again_at_the_next_frame();  /* its pictures made to be copied from, or not */
}

const void *ngl_vk_window_pixels(uint32_t *width, uint32_t *height, uint32_t *format)
{
    const bool has_a_window = !renderer.gpu.is_borrowed() && renderer.swapchain.surface() != VK_NULL_HANDLE;

    return renderer.window_readback.pixels(has_a_window, width, height, format);
}
