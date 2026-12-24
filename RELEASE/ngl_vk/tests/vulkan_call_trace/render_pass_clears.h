// Which part of a clear value a render pass uses. VkClearValue is a union of a color (16 bytes) and a depth and stencil
// (8 bytes): which one it is, or whether it is read at all, is only known from the render pass's attachments, and the
// rest of the union may hold anything.
#pragma once

#include <map>
#include <vector>

#include <vulkan/vulkan.h>

class RenderPassClears {
public:
    enum Use { NOTHING, COLOR, DEPTH_AND_STENCIL };

    void made(VkRenderPass pass, const VkRenderPassCreateInfo &info)
    {
        std::vector<Use> &uses = uses_of_[pass];

        uses.clear();
        for (uint32_t i = 0; i < info.attachmentCount; i++)
            uses.push_back(use_of(info.pAttachments[i]));
    }
    Use use(VkRenderPass pass, uint32_t attachment) const
    {
        const auto found = uses_of_.find(pass);

        return found != uses_of_.end() && attachment < found->second.size() ? found->second[attachment] : NOTHING;
    }

private:
    static bool has_depth_or_stencil(VkFormat format)
    {
        return format >= VK_FORMAT_D16_UNORM && format <= VK_FORMAT_D32_SFLOAT_S8_UINT;
    }
    static Use use_of(const VkAttachmentDescription &attachment)
    {
        const bool cleared = attachment.loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR;

        if (has_depth_or_stencil(attachment.format))
            return cleared || attachment.stencilLoadOp == VK_ATTACHMENT_LOAD_OP_CLEAR ? DEPTH_AND_STENCIL : NOTHING;
        return cleared ? COLOR : NOTHING;
    }

    std::map<VkRenderPass, std::vector<Use>> uses_of_;
};
