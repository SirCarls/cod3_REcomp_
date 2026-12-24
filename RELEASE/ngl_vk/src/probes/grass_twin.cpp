#include "grass_twin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../ngl_vk_functions.h"

namespace {

void GrassTwin::make(const VkGraphicsPipelineCreateInfo &grass, const MultisampledHalf &half, bool plain_multiply)
{
    // grass.vert's switches: PROBE_FINITE, PROBE_NO_VERTEX_TEXTURES and (tr8) PLAIN_MULTIPLY
    const int32_t finite = loss_probe_.is_on(NGL_VK_F1_FINITE) ? 1 : 0;
    const int32_t no_vertex_textures = loss_probe_.is_on(NGL_VK_F1_NO_VERTEX_TEXTURES) ? 1 : 0;
    const int32_t values[3] = { finite, no_vertex_textures, plain_multiply ? 1 : 0 };
    const VkSpecializationMapEntry entries[3] = { { 2, 0, sizeof(int32_t) }, { 3, sizeof(int32_t), sizeof(int32_t) },
                                                  { 4, 2 * sizeof(int32_t), sizeof(int32_t) } };
    const VkSpecializationInfo special = { 3, entries, sizeof values, values };
    VkGraphicsPipelineCreateInfo info = grass;
    VkPipelineMultisampleStateCreateInfo multisample = *grass.pMultisampleState;
    VkPipelineInputAssemblyStateCreateInfo assembly = *grass.pInputAssemblyState;
    VkPipelineShaderStageCreateInfo stages[2];

    if (!loss_probe_.is_on(NGL_VK_F1_GRASS_TWIN) || grass.stageCount != 2u)
        return;
    if (pipeline_) {    // (made again with the grass: apply_reversed_depth, the GPU idle)
        vkDestroyPipeline(gpu_.device(), pipeline_, NULL);
        pipeline_ = VK_NULL_HANDLE;
        loss_probe_.set_grass_twin_in_use(false);
    }
    if (half.samples < 2u || !half.pass) {
        fprintf(stderr, "[ngl_vk] F1 probe: no grass twin: MSAA isn't in use\n");
        return;
    }
    memcpy(stages, grass.pStages, sizeof stages);
    stages[0].pSpecializationInfo = &special;
    multisample.rasterizationSamples = (VkSampleCountFlagBits)half.samples;
    if (loss_probe_.is_on(NGL_VK_F1_GRASS_LIST)) {
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        assembly.primitiveRestartEnable = VK_FALSE;
    }
    info.pStages = stages;
    info.pMultisampleState = &multisample;
    info.pInputAssemblyState = &assembly;
    info.renderPass = half.pass;
    if (pipeline_cache_.make_pipelines(1, &info, NULL, &pipeline_) != VK_SUCCESS) {
        pipeline_ = VK_NULL_HANDLE;
        fprintf(stderr, "[ngl_vk] F1 probe: the grass twin couldn't be made\n");
        return;
    }
    made_for_ = half;
    loss_probe_.set_grass_twin_in_use(true);
    fprintf(stderr, "[ngl_vk] F1 probe: grass twin made: %u samples, %s, finite %s, vertex textures %s\n",
            half.samples, loss_probe_.is_on(NGL_VK_F1_GRASS_LIST) ? "a list" : "strips with restart",
            finite ? "forced" : "as the game", no_vertex_textures ? "none" : "read");
}

void GrassTwin::make_list(const uint16_t *strips, uint32_t strip_index_count)
{
    uint32_t made = 0;

    if (!loss_probe_.is_on(NGL_VK_F1_GRASS_TWIN) || !loss_probe_.is_on(NGL_VK_F1_GRASS_LIST) || list_.handle ||
        !strip_index_count)
        return;
    if (!fill_list(strips, strip_index_count, &made)) {
        free(list_indices_of_);
        list_indices_of_ = nullptr;
        list_.handle = VK_NULL_HANDLE;
        fprintf(stderr, "[ngl_vk] F1 probe: no grass list: the twin draws the strips\n");
        return;
    }
    strip_index_count_ = strip_index_count;
    fprintf(stderr, "[ngl_vk] F1 probe: grass as a list: %u strip indices, %u list indices\n", strip_index_count,
            made);
}

// The list worked out and copied into its buffer; false when there is no memory for it or nothing in it.
bool GrassTwin::fill_list(const uint16_t *strips, uint32_t strip_index_count, uint32_t *list_index_count)
{
    uint16_t *const list = (uint16_t *)malloc((size_t)strip_index_count * 3u * sizeof *list);
    uint32_t made = 0, in_this_strip = 0;
    bool filled;

    list_indices_of_ = (uint32_t *)malloc(((size_t)strip_index_count + 1u) * sizeof *list_indices_of_);
    if (!list || !list_indices_of_) {
        free(list);
        return false;
    }
    list_indices_of_[0] = 0;
    for (uint32_t i = 0; i < strip_index_count; i++) {
        if (strips[i] == 0xFFFFu) {
            in_this_strip = 0;
        } else if (++in_this_strip >= 3u) {     // a strip's triangle i-2, i-1, i, every second one turned (as Vulkan's)
            const uint16_t first = strips[i - 2], second = strips[i - 1], third = strips[i];

            if (first != second && second != third && first != third) {     // (a strip's joins have no area: left out)
                list[made++] = (in_this_strip & 1u) ? first : second;
                list[made++] = (in_this_strip & 1u) ? second : first;
                list[made++] = third;
            }
        }
        list_indices_of_[i + 1] = made;
    }
    filled = made && gpu_.make_host_buffer((VkDeviceSize)made * sizeof *list, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                                           &list_) == 0;
    if (filled)
        memcpy(list_.mapped, list, (size_t)made * sizeof *list);
    free(list);
    *list_index_count = made;
    return filled;
}

void GrassTwin::destroy()
{
    vkDestroyPipeline(gpu_.device(), pipeline_, NULL);
    gpu_.destroy(&list_);
    free(list_indices_of_);
    pipeline_ = VK_NULL_HANDLE;
    made_for_ = MultisampledHalf();
    said_why_not_ = false;
    list_indices_of_ = nullptr;
    strip_index_count_ = 0;
    view_ = 0;
}

bool GrassTwin::can_draw_in(const MultisampledHalf &half)
{
    if (!pipeline_)
        return false;
    if (loss_probe_.is_on(NGL_VK_F1_GRASS_LIST) && !list_.handle) {
        if (!said_why_not_)
            fprintf(stderr, "[ngl_vk] F1 probe: the grass twin is a list but no list was made: not drawn\n");
        said_why_not_ = true;
        return false;
    }
    if (loss_probe_.is_on(NGL_VK_F1_PASS_CHECK) &&
        (made_for_.pass != half.pass || made_for_.samples != half.samples)) {
        if (!said_why_not_)
            fprintf(stderr, "[ngl_vk] F1 probe: pass check: the twin was made for pass %p at %u samples, the pass is "
                    "%p at %u: not drawn\n", (void *)(uintptr_t)made_for_.pass, made_for_.samples,
                    (void *)(uintptr_t)half.pass, half.samples);
        said_why_not_ = true;
        return false;
    }
    return true;
}

uint32_t GrassTwin::list_index_count(uint32_t strip_index_count) const
{
    return strip_index_count <= strip_index_count_ ? list_indices_of_[strip_index_count] : 0u;
}

uint32_t GrassTwin::patches_to_draw(uint32_t count) const
{
    return most_patches_ && count > most_patches_ ? most_patches_ : count;
}

}  // namespace
