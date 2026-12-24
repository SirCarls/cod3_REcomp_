/* Part of ngl_vk.cpp (included there, in order; lines 13078-13328 of the one-file version): what a game calls to have
 * the final picture drawn into an image it owns. The class PictureOutput does it (../window/picture_output.h) since
 * step 6. */

int ngl_vk_output(uint64_t image, uint64_t view, uint32_t format, uint32_t width, uint32_t height,
                  uint32_t after_stages, uint32_t final_layout, uint32_t ready_stages, uint32_t ready_access,
                  const uint32_t *table)
{
    PictureOutput::Image output;

    if (!renderer.gpu.is_borrowed() || !vk.drawn)
        return -1;
    output.image = handle_from_bits<VkImage>(image);
    output.view = handle_from_bits<VkImageView>(view);
    output.format = (VkFormat)format;
    output.size = { width, height };
    output.last_used_in = (VkPipelineStageFlags)after_stages;
    output.layout_after = (VkImageLayout)final_layout;
    output.next_use = (VkAccessFlags)ready_access;
    output.next_used_in = (VkPipelineStageFlags)ready_stages;
    return renderer.picture_output.draw(finished_picture(), output, table);
}
