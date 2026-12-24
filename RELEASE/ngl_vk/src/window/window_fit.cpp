#include "window_fit.h"

#include <stdio.h>

namespace {

void WindowFit::choose_scaling(int scaling)
{
    scaling_ = scaling == NGL_VK_SCALE_SHARP || scaling == NGL_VK_SCALE_INTEGER || scaling == NGL_VK_SCALE_CAS ||
               scaling == NGL_VK_SCALE_FSR ? scaling : NGL_VK_SCALE_SMOOTH;
}

void WindowFit::choose(int fit)
{
    chosen_ = fit == NGL_VK_FIT_STRETCH || fit == NGL_VK_FIT_CENTER ? fit : NGL_VK_FIT_ASPECT;
    was_chosen_ = true;
}

int WindowFit::in_effect() const
{
    if (was_chosen_)
        return chosen_;
    return centered_unless_chosen_ ? NGL_VK_FIT_CENTER : NGL_VK_FIT_ASPECT;
}

int WindowFit::scaling_in_use()
{
    const int fit = in_effect();
    // [rexglue-native thread2] 2026-12-01 winfit: INTEGER keeps whole multiples, which a non-uniform stretch can't
    // have, so under STRETCH it is SHARP (nearest).
    const bool integer_is_stretched = scaling_ == NGL_VK_SCALE_INTEGER && fit == NGL_VK_FIT_STRETCH;
    // (owner's decision 12-01) CENTER means exactly the drawn pixels, so CAS and FSR, which change them, are left out
    // under CENTER: 1:1 is a plain copy, the ASPECT fallback linear.
    const bool filter_is_left_out = (scaling_ == NGL_VK_SCALE_CAS || scaling_ == NGL_VK_SCALE_FSR) &&
                                    fit == NGL_VK_FIT_CENTER;

    if (integer_is_stretched && !said_integer_is_stretched_)
        fprintf(stderr, "[ngl_vk] whole-multiple scaling (INTEGER) with the STRETCH fit: shown sharp "
                "(as SHARP), stretched\n");
    if (filter_is_left_out && !said_filter_is_left_out_)
        fprintf(stderr, "[ngl_vk] AMD %s is not used with the CENTER fit (the drawn pixels exactly)\n",
                scaling_ == NGL_VK_SCALE_CAS ? "CAS" : "FSR 1");
    said_integer_is_stretched_ = integer_is_stretched;
    said_filter_is_left_out_ = filter_is_left_out;
    if (integer_is_stretched)
        return NGL_VK_SCALE_SHARP;
    return filter_is_left_out ? NGL_VK_SCALE_SMOOTH : scaling_;
}

// A place of this size in the middle of the window (never larger than it).
static VkRect2D centered(VkExtent2D size, VkExtent2D window)
{
    VkRect2D place;

    place.offset.x = (int32_t)((window.width - size.width) / 2u);
    place.offset.y = (int32_t)((window.height - size.height) / 2u);
    place.extent = size;
    return place;
}

VkRect2D WindowFit::place(int fit, VkExtent2D picture, VkExtent2D window)
{
    VkExtent2D size;

    if (!picture.width || !picture.height || !window.width || !window.height)
        return VkRect2D();
    if (fit == NGL_VK_FIT_STRETCH) {
        size = window;
    } else if (fit == NGL_VK_FIT_CENTER && picture.width <= window.width && picture.height <= window.height) {
        size = picture;
    } else if ((uint64_t)window.width * picture.height <= (uint64_t)window.height * picture.width) {
        // ASPECT (or CENTER's fallback): the width limits, the height rounded to nearest
        size.width = window.width;
        size.height = (uint32_t)(((uint64_t)picture.height * window.width * 2u + picture.width) /
                                 (2u * (uint64_t)picture.width));
    } else {
        // the height limits
        size.height = window.height;
        size.width = (uint32_t)(((uint64_t)picture.width * window.height * 2u + picture.height) /
                                (2u * (uint64_t)picture.height));
    }
    return centered(size, window);
}

VkRect2D WindowFit::place_in_use(VkExtent2D picture, VkExtent2D window) const
{
    const int fit = in_effect();

    if (scaling_ == NGL_VK_SCALE_INTEGER && fit == NGL_VK_FIT_ASPECT && picture.width && picture.height &&
        picture.width <= window.width && picture.height <= window.height) {
        const uint32_t times_across = window.width / picture.width, times_down = window.height / picture.height;
        const uint32_t times = times_across < times_down ? times_across : times_down;       // (at least 1: it fits)

        return centered({ picture.width * times, picture.height * times }, window);
    }
    return place(fit, picture, window);
}

void WindowFit::say_if_too_large_to_center(VkExtent2D picture, const char *where, VkExtent2D window, bool *said) const
{
    const bool too_large = in_effect() == NGL_VK_FIT_CENTER &&
                           (picture.width > window.width || picture.height > window.height);

    if (too_large && !*said)
        fprintf(stderr, "[ngl_vk] the target (%u x %u) is larger than %s (%u x %u): CENTER shows it fitted "
                "(ASPECT) until it fits\n", picture.width, picture.height, where, window.width, window.height);
    *said = too_large;
}

}  // namespace
