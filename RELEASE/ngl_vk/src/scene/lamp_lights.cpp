#include "lamp_lights.h"

#include <stdio.h>
#include <string.h>

#include "../ngl_vk_functions.h"
#include "../picture_formats.h"

namespace {

void LampLights::destroy()
{
    lamps_.destroy();
    falloff_.destroy();
    maps_.destroy();
    casters_.destroy();
    gpu_.destroy(&rows_);
    vkDestroyFramebuffer(gpu_.device(), maps_framebuffer_, NULL);
    gpu_.destroy(&maps_picture_);
    rows_ = {};
    maps_picture_ = {};
    maps_framebuffer_ = VK_NULL_HANDLE;
    row_room_ = 0;
    squares_ = {};
    map_count_ = 0;
    maps_are_readable_ = false;
}

void LampLights::take(const ngl_vk_lamp_frame &frame)
{
    const uint32_t map_count = frame.map_count < NGL_VK_LAMP_MAPS ? frame.map_count : NGL_VK_LAMP_MAPS;

    slope_bias_ = frame.slope_bias;
    constant_bias_ = frame.constant_bias;
    if (!lamps_.copy(frame.lamps, frame.lamp_count) ||
        !falloff_.copy(reinterpret_cast<const FalloffColor *>(frame.falloff), frame.falloff_count)) {
        lamps_.clear();
        falloff_.clear();
    }
    if (!lamps_.count() || !maps_.copy(frame.maps, map_count) || !casters_.copy(frame.casters, frame.caster_count) ||
        !maps_are_sound())
        leave_the_maps_out();
}

bool LampLights::maps_are_sound() const
{
    for (uint32_t k = 0; k < maps_.count(); k++) {
        const ngl_vk_lamp_map &map = maps_[k];

        if (!map.size || map.size > NGL_VK_LAMP_MAP_SIZE || map.first_caster > casters_.count() ||
            map.caster_count > casters_.count() - map.first_caster)
            return false;
    }
    return true;
}

bool LampLights::is_sound(uint32_t lamp) const
{
    if (!lamp || lamp > lamps_.count())
        return false;
    const ngl_vk_lamp &named = lamps_[lamp - 1u];

    return named.falloff_count && named.first_falloff <= falloff_.count() &&
           named.falloff_count <= falloff_.count() - named.first_falloff;
}

void LampLights::leave_the_maps_out()
{
    maps_.clear();
    casters_.clear();
}

bool LampLights::write(ngl_vk_mesh_draw *draws, uint32_t draw_count, VkRenderPass map_pass)
{
    const VkBuffer rows_before = rows_.handle;
    const VkImageView maps_before = maps_picture_.view;
    bool drawable = lamps_.count() != 0;

    map_count_ = 0;
    if (drawable && maps_.count() && make_room_for_maps(maps_.count(), map_pass))
        map_count_ = maps_.count();
    drawable = drawable && make_room_for_rows(rows_before_draws() + kDrawRows * draw_count);
    if (drawable) {
        row(0)[0] = static_cast<float>(rows_before_draws());
        for (uint32_t number = 0; number < lamps_.count(); number++)
            write_lamp(number);
        for (uint32_t k = 0; k < falloff_.count(); k++)
            memcpy(row(1u + kLampRows * lamps_.count() + k), falloff_[k].color, sizeof falloff_[k].color);
    }
    for (uint32_t i = 0; i < draw_count; i++) {
        if (drawable && is_sound(draws[i].lamp))
            write_draw(draws[i], i);
        else
            draws[i].lamp = 0;
    }
    lamps_.clear();
    falloff_.clear();
    casters_.clear();
    return rows_.handle != rows_before || maps_picture_.view != maps_before;
}

void LampLights::write_lamp(uint32_t number) const
{
    const ngl_vk_lamp &lamp = lamps_[number];
    float *const place = row(1u + kLampRows * number), *const color = place + kRowFloats,
          *const direction = color + kRowFloats, *const cone = direction + kRowFloats,
          *const to_map = cone + kRowFloats, *const square = to_map + 4u * kRowFloats;
    const bool has_map = reads_a_map(lamp);

    memcpy(place, lamp.place, sizeof lamp.place);
    place[3] = lamp.inverse_radius;
    memcpy(color, lamp.color, sizeof lamp.color);
    color[3] = has_map ? 1.0f : 0.0f;
    memcpy(direction, lamp.direction, sizeof lamp.direction);
    direction[3] = static_cast<float>(1u + kLampRows * lamps_.count() + lamp.first_falloff);
    cone[0] = lamp.cone_scale;
    cone[1] = lamp.cone_offset;
    cone[2] = lamp.cone_power;
    cone[3] = lamp.shadow_strength;
    for (uint32_t to = 0; to < 4; to++)         // the matrix takes a row vector: a row here is one of its columns
        for (uint32_t from = 0; from < 4; from++)
            to_map[to * kRowFloats + from] = lamp.to_shadow_map[from * 4u + to];
    memset(square, 0, kRowFloats * sizeof(float));
    if (has_map) {
        const VkRect2D at = square_of(lamp.shadow_map - 1u);

        square[0] = static_cast<float>(at.offset.x);
        square[1] = static_cast<float>(at.offset.y);
        square[2] = static_cast<float>(at.extent.width);
    }
}

VkRect2D LampLights::square_of(uint32_t map) const
{
    const uint32_t side = maps_[map].size;

    return { { (int32_t)(map % squares_.across * NGL_VK_LAMP_MAP_SIZE),
               (int32_t)(map / squares_.across * NGL_VK_LAMP_MAP_SIZE) },
             { side, side } };
}

void LampLights::write_draw(const ngl_vk_mesh_draw &draw, uint32_t slot) const
{
    float *const names = row(rows_before_draws() + kDrawRows * slot), *const to_eye = names + kRowFloats,
          *const baked = to_eye + 3u * kRowFloats;

    names[0] = static_cast<float>(1u + kLampRows * (draw.lamp - 1u));
    names[1] = static_cast<float>(draw.lamp_share);
    names[2] = static_cast<float>(lamps_[draw.lamp - 1u].falloff_count);
    names[3] = 0.0f;
    for (uint32_t to = 0; to < 3; to++)
        for (uint32_t from = 0; from < 4; from++)
            to_eye[to * kRowFloats + from] = draw.world[from * 4u + to];
    memcpy(baked, draw.lamp_baked, sizeof draw.lamp_baked);
}

bool LampLights::make_room_for_rows(uint32_t wanted)
{
    uint32_t room = row_room_ ? row_room_ : 1024u;
    GpuBuffer larger;

    if (wanted <= row_room_)
        return true;
    while (room < wanted)
        room *= 2u;
    if (gpu_.make_host_buffer((VkDeviceSize)room * kRowFloats * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                              &larger)) {
        gpu_.destroy(&larger);
        return false;
    }
    gpu_.destroy(&rows_);
    rows_ = larger;
    row_room_ = room;
    fprintf(stderr, "[ngl_vk] the lamps' rows: room for %u (%u KiB)\n", room,
            (unsigned)((uint64_t)room * kRowFloats * sizeof(float) >> 10));
    return true;
}

LampLights::Squares LampLights::squares_for(uint32_t maps)
{
    Squares squares = { 1, 1 };

    while (squares.count() < maps) {
        if (squares.across <= squares.down)
            squares.across *= 2u;
        else
            squares.down *= 2u;
    }
    return squares;
}

bool LampLights::make_room_for_maps(uint32_t wanted, VkRenderPass map_pass)
{
    const Squares squares = squares_for(wanted);
    const VkExtent2D size = { squares.across * NGL_VK_LAMP_MAP_SIZE, squares.down * NGL_VK_LAMP_MAP_SIZE };
    GpuImage picture;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;

    if (wanted <= squares_.count())
        return true;
    if (gpu_.make_image(size.width, size.height, 1, DEPTH_FORMAT,
                        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &picture) ||
        gpu_.make_framebuffer(map_pass, picture.view, size, &framebuffer) != VK_SUCCESS) {
        gpu_.destroy(&picture);
        return false;
    }
    vkDestroyFramebuffer(gpu_.device(), maps_framebuffer_, NULL);
    gpu_.destroy(&maps_picture_);
    maps_picture_ = picture;
    maps_framebuffer_ = framebuffer;
    squares_ = squares;
    maps_are_readable_ = false;
    fprintf(stderr, "[ngl_vk] the lamps' shadow maps: room for %u (%u MiB)\n", squares.count(),
            (unsigned)((uint64_t)size.width * size.height * 4u >> 20));
    return true;
}

void LampLights::point(VkDescriptorSet set, VkSampler comparing_sampler, const StandIns &stand_ins) const
{
    const VkDescriptorBufferInfo rows = { rows_.handle ? rows_.handle : stand_ins.rows, 0, VK_WHOLE_SIZE };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };

    if (set == VK_NULL_HANDLE)
        return;
    gpu_.point_image(set, 5, comparing_sampler, maps_picture_.view ? maps_picture_.view : stand_ins.shadow_map,
                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    write.dstSet = set;
    write.dstBinding = 6;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.pBufferInfo = &rows;
    vkUpdateDescriptorSets(gpu_.device(), 1, &write, 0, NULL);
}

void LampLights::begin_maps(VkCommandBuffer commands, VkRenderPass map_pass)
{
    VkRenderPassBeginInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkClearValue far_end;

    far_end.depthStencil = { 1.0f, 0 };     // the sun's shadow maps' depth: 0 at the light
    pass.renderPass = map_pass;
    pass.framebuffer = maps_framebuffer_;
    pass.renderArea.extent = { squares_.across * NGL_VK_LAMP_MAP_SIZE, squares_.down * NGL_VK_LAMP_MAP_SIZE };
    pass.clearValueCount = 1;
    pass.pClearValues = &far_end;
    vkCmdBeginRenderPass(commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
}

void LampLights::end_maps(VkCommandBuffer commands)
{
    vkCmdEndRenderPass(commands);
    maps_are_readable_ = true;
}

void LampLights::enter_map(VkCommandBuffer commands, uint32_t number) const
{
    const VkRect2D square = square_of(number);
    const VkViewport view = { (float)square.offset.x,     (float)square.offset.y,      (float)square.extent.width,
                              (float)square.extent.height, 0.0f,                       1.0f };

    vkCmdSetViewport(commands, 0, 1, &view);
    vkCmdSetScissor(commands, 0, 1, &square);
}

}  // namespace
