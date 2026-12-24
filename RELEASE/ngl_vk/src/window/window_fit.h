// Where the finished picture goes in the window (or in the image a game shows itself) and how it is scaled into it:
// the player's two choices, and the arithmetic that places a picture by them.
//
// Both choices are settings: they stay across ngl_vk_shutdown.
#pragma once

#include <stdint.h>

#include "../vulkan_types.h"
#include "ngl_vk.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class WindowFit {
public:
    // ----- The choices (ngl_vk.h, ngl_vk_set_window_scaling and ngl_vk_set_window_fit)

    // NGL_VK_SCALE_*; anything else is NGL_VK_SCALE_SMOOTH, the default: the window copy as it always was.
    void choose_scaling(int scaling);
    // The scaling of the frame about to be shown: the chosen one, but for two that don't go with the fit in effect
    // (said once while that lasts).
    int scaling_in_use();
    // NGL_VK_FIT_*; anything else is NGL_VK_FIT_ASPECT.
    void choose(int fit);
    // [rexglue-native thread2] 2026-11-24: the game sizes the target itself (ngl_vk_set_target_size; once is enough).
    // It then asks for its picture at the size it is shown, so the picture is shown one to one, centered, until another
    // fit is chosen. A game that never does keeps the copy scaled to fit, exactly as before.
    void center_unless_chosen() { centered_unless_chosen_ = true; }

    // [rexglue-native thread2] 2026-12-01 winfit: the fit in effect, NGL_VK_FIT_*.
    int in_effect() const;

    // ----- The arithmetic, in whole pixels and integers only, so that both window copies and a caller mapping the
    // mouse get exactly the same numbers on every platform.

    // The place of a picture in a window for one fit. The rounding is the window copy's since 2026-11-24 (nearest,
    // halves up), so a picture whose fitted size is its own size is found exactly (1440 x 1080 into 1920 x 1080:
    // 240,0 1440 x 1080). Nothing to place, or nowhere to put it: an empty place at 0, 0.
    static VkRect2D place(int fit, VkExtent2D picture, VkExtent2D window);
    // The place the renderer really uses, the one source of truth for both window copies and the games' mouse
    // mapping: the fit in effect, and INTEGER's whole multiple under ASPECT (the multiple is worked out here only, so
    // no caller derives it again). Under CENTER INTEGER changes nothing (1:1 is a whole multiple; the fallback is
    // ASPECT's place, shown nearest), under STRETCH it is SHARP (WindowCopy).
    VkRect2D place_in_use(VkExtent2D picture, VkExtent2D window) const;

    // CENTER with a picture larger than its place shows it fitted (place() does that itself): says so once, until it
    // fits again. where: the place in words. said: the caller's, one for each place.
    void say_if_too_large_to_center(VkExtent2D picture, const char *where, VkExtent2D window, bool *said) const;

private:
    int scaling_ = NGL_VK_SCALE_SMOOTH;
    int chosen_ = NGL_VK_FIT_ASPECT;
    // A flag of its own, not a magic enum value: until a fit is chosen the one in effect depends on who sizes the
    // target (which is what each game had before), and once chosen it always wins.
    bool was_chosen_ = false;
    bool centered_unless_chosen_ = false;
    bool said_integer_is_stretched_ = false, said_filter_is_left_out_ = false;
};

}  // namespace
