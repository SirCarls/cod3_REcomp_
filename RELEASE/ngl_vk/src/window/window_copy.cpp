#include "window_copy.h"

#include <stdio.h>

#include "../ngl_vk_functions.h"

namespace {

// ----- The line in the log

bool WindowCopy::Showing::is_one_to_one() const
{
    return same_size(picture, place.extent);
}

// (sharpened is left out: a sharpening that fails says so itself)
bool WindowCopy::Showing::is_same_as(const Showing &other) const
{
    return same_size(picture, other.picture) && same_size(window, other.window) &&
           place.offset.x == other.place.offset.x && place.offset.y == other.place.offset.y &&
           same_size(place.extent, other.place.extent) && fit == other.fit && scaling == other.scaling &&
           easu_passes == other.easu_passes && color_table == other.color_table;
}

void WindowCopy::say(const Showing &showing) const
{
    static const char *const fits[] = { "fitted", "stretched", "centered" };
    const VkRect2D &place = showing.place;
    const char *how = "smooth";
    char fsr[64];

    if (showing.easu_passes) {
        snprintf(fsr, sizeof fsr, "AMD FSR 1 (%d EASU pass%s, then RCAS)", showing.easu_passes,
                 showing.easu_passes > 1 ? "es" : "");
        how = fsr;
    } else if (showing.sharpened) {
        how = showing.scaling == NGL_VK_SCALE_CAS ? "AMD CAS" : "AMD FSR 1 asked, not scaled up: AMD CAS";
    } else if (showing.is_one_to_one()) {
        how = "same size, exact (nearest)";
    } else if (showing.scaling == NGL_VK_SCALE_SHARP) {
        how = "sharp";
    } else if (showing.scaling == NGL_VK_SCALE_INTEGER) {
        how = "whole multiples, sharp";
    }
    fprintf(stderr, "[ngl_vk] the picture (%u x %u) shown %s at %d,%d as %d x %d in the window's %u x %u, %s%s\n",
            showing.picture.width, showing.picture.height, fits[showing.fit], (int)place.offset.x,
            (int)place.offset.y, (int)place.extent.width, (int)place.extent.height, showing.window.width,
            showing.window.height, how, showing.sharpened && showing.color_table ? ", after the color table" : "");
}

// ----- The copy

// The whole of an image (in TRANSFER_SRC_OPTIMAL) scaled to its place in another (in TRANSFER_DST_OPTIMAL).
void WindowCopy::copy(VkImage from, VkExtent2D from_size, VkImage into, const VkRect2D &place,
                      VkFilter filter) const
{
    VkImageBlit blit = {};

    blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    blit.srcSubresource.layerCount = 1;
    blit.srcOffsets[1].x = (int32_t)from_size.width;
    blit.srcOffsets[1].y = (int32_t)from_size.height;
    blit.srcOffsets[1].z = 1;
    blit.dstSubresource = blit.srcSubresource;
    blit.dstOffsets[0].x = place.offset.x;
    blit.dstOffsets[0].y = place.offset.y;
    blit.dstOffsets[1].x = place.offset.x + (int32_t)place.extent.width;
    blit.dstOffsets[1].y = place.offset.y + (int32_t)place.extent.height;
    blit.dstOffsets[1].z = 1;
    vkCmdBlitImage(commands_.buffer(), from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, into,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, filter);
}

// The place is the one the games map the mouse with too (WindowFit::place_in_use, INTEGER's whole multiple included).
// The scaling is separate from it ([acct2-fh]): SMOOTH filters; SHARP and INTEGER copy each pixel as it is (under
// STRETCH INTEGER is SHARP); CAS and FSR draw the picture at the size of its place first, and that is copied as it
// is (never under CENTER, which is exactly the drawn pixels). A place of the picture's own size is copied as it is
// under every fit.
void WindowCopy::record(const FinishedPicture &picture, const WindowPictures &window, uint32_t index)
{
    const VkImage into = window.images[index];
    Showing showing;

    showing.picture = picture.size;
    showing.window = window.size;
    showing.fit = fit_.in_effect();
    showing.scaling = fit_.scaling_in_use();
    showing.place = fit_.place_in_use(picture.size, window.size);

    const VkRect2D &place = showing.place;

    fit_.say_if_too_large_to_center(picture.size, "the window", window.size, &said_too_large_to_center_);
    // [acct2-fh] FSR 1 when the picture is scaled up, with an EASU pass for each doubling; else CAS. Under STRETCH the
    // place's two axes scale differently: EASU and RCAS take each axis's size on its own.
    showing.sharpened = (showing.scaling == NGL_VK_SCALE_CAS || showing.scaling == NGL_VK_SCALE_FSR) &&
                        !sharpening_.has_failed() && place.extent.width && place.extent.height;
    if (showing.sharpened && showing.scaling == NGL_VK_SCALE_FSR)
        showing.easu_passes = sharpening_.easu_passes(picture.size, place.extent);
    showing.color_table = color_table_.is_on();
    if (!showing.is_same_as(said_)) {
        say(showing);
        said_ = showing;
    }

    commands_.image_barrier(into, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                            VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT);
    // [rexglue-native thread2] 2026-12-01 winfit: with bars, the whole image black every present first, so that a bar
    // never shows an older frame (vkCmdClearColorImage clears whole images only; one clear is a fast clear on most
    // GPUs, cheaper than up to four rectangles drawn). Without bars the copy writes every pixel.
    if (place.offset.x > 0 || place.offset.y > 0 || place.extent.width < window.size.width ||
        place.extent.height < window.size.height) {
        const VkClearColorValue black = { { 0.0f, 0.0f, 0.0f, 1.0f } };
        const VkImageSubresourceRange whole = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };

        vkCmdClearColorImage(commands_.buffer(), into, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &whole);
        commands_.image_barrier(into, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    }

    // [acct2-fh] 11-14 stage 5c: the color table first, at the picture's size; CAS and FSR 1 work from that
    FinishedPicture through_table, sharpened;
    const FinishedPicture *shown = &picture;

    if (color_table_.record(picture, &through_table))
        shown = &through_table;
    if (showing.sharpened && sharpening_.record(*shown, shown == &through_table, place.extent, showing.easu_passes,
                                                &sharpened))
        shown = &sharpened;

    const bool as_it_is = same_size(shown->size, place.extent) || showing.scaling == NGL_VK_SCALE_SHARP ||
                          showing.scaling == NGL_VK_SCALE_INTEGER;

    copy(shown->image, shown->size, into, place, as_it_is ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    if (!overlay_.record(window, index, place))
        commands_.image_barrier(into, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, window.layout_to_show,
                                VK_ACCESS_TRANSFER_WRITE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    readback_.record(window, index);
}

}  // namespace
