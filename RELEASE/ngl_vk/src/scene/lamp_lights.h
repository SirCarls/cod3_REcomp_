// The frame's lamps: lights with a place, a reach and a shadow map of their own (ngl_vk.h ngl_vk_set_lamps).
//
// The game gives a frame's lamps before its draws. With the draws come the lamps' rows, which shaders/lamp_light.glsl
// reads, and the shadow maps' casters, which take their places in the frame's list of draws after the draws of the
// picture (parts/24), so they have slots of their own there and are never part of the picture. The maps lie side by
// side in one picture, a square each, drawn in one pass before the picture is (parts/26b).
//
// Nothing is made before the first frame with a lamp: until then the shader's two bindings show something else that is
// there already (StandIns), and no draw reads them.
#pragma once

#include <stdint.h>

#include "../../include/ngl_vk.h"
#include "../device/gpu_device.h"
#include "growing_list.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class LampLights {
public:
    // What the shader's bindings show while there are no lamps: any depth picture and any storage buffer.
    struct StandIns {
        VkImageView shadow_map;
        VkBuffer rows;
    };

    constexpr explicit LampLights(const GpuDevice &gpu) : gpu_(gpu) {}
    // At ngl_vk_shutdown, with the GPU idle and the device still there.
    void destroy();

    // ----- Taking a frame. The last frame must be finished for write().

    // The lamps of the next frame's draws, copied.
    void take(const ngl_vk_lamp_frame &frame);
    const ngl_vk_mesh_draw *casters() const { return casters_.items(); }
    uint32_t caster_count() const { return casters_.count(); }
    // There is no room for them among the draws: the frame's lamps have no shadow maps.
    void leave_the_maps_out();
    // Writes the taken lamps' rows and those of the draws that have one; a draw whose lamp isn't there loses it. The
    // taken lamps are then used up. map_pass: the render pass of one depth picture, cleared and then read.
    // True when a set must be pointed again (point): the maps' picture or the rows' buffer is a new one.
    bool write(ngl_vk_mesh_draw *draws, uint32_t draw_count, VkRenderPass map_pass);

    // ----- The shader's bindings

    // Points a mesh set's two bindings at the lamps, or at the stand-ins. The sampler compares as the sun's does.
    void point(VkDescriptorSet set, VkSampler comparing_sampler, const StandIns &stand_ins) const;

    // ----- Drawing the shadow maps (parts/26b)

    // There are maps to draw, or a new picture that must be cleared before anything reads it.
    bool maps_are_due() const { return maps_picture_.view && (map_count_ || !maps_are_readable_); }
    void begin_maps(VkCommandBuffer commands, VkRenderPass map_pass);
    void end_maps(VkCommandBuffer commands);
    uint32_t map_count() const { return map_count_; }
    const ngl_vk_lamp_map &map(uint32_t number) const { return maps_[number]; }
    // The map's square in the picture, as what is drawn next is held to.
    void enter_map(VkCommandBuffer commands, uint32_t number) const;
    float slope_bias() const { return slope_bias_; }
    float constant_bias() const { return constant_bias_; }

private:
    // The rows of shaders/lamp_light.glsl, four floats each.
    static constexpr uint32_t kRowFloats = 4;
    static constexpr uint32_t kLampRows = 9;
    static constexpr uint32_t kDrawRows = 6;

    // How many squares the maps' picture has, across and down.
    struct Squares {
        uint32_t across = 0, down = 0;
        uint32_t count() const { return across * down; }
    };
    static Squares squares_for(uint32_t maps);

    float *row(uint32_t number) const { return static_cast<float *>(rows_.mapped) + number * kRowFloats; }
    uint32_t rows_before_draws() const { return 1u + kLampRows * lamps_.count() + falloff_.count(); }
    bool make_room_for_rows(uint32_t wanted);
    bool make_room_for_maps(uint32_t wanted, VkRenderPass map_pass);
    // The maps' casters and sizes, and a lamp's number and falloff curve, are within what the frame gave.
    bool maps_are_sound() const;
    bool is_sound(uint32_t lamp) const;
    VkRect2D square_of(uint32_t map) const;     // the map's place in the picture
    void write_lamp(uint32_t number) const;
    void write_draw(const ngl_vk_mesh_draw &draw, uint32_t slot) const;
    bool reads_a_map(const ngl_vk_lamp &lamp) const { return lamp.shadow_map && lamp.shadow_map <= map_count_; }

    const GpuDevice &gpu_;

    // As the game gave them
    struct FalloffColor {
        float color[3];
    };
    GrowingList<ngl_vk_lamp> lamps_;
    GrowingList<FalloffColor> falloff_;
    GrowingList<ngl_vk_lamp_map> maps_;
    GrowingList<ngl_vk_mesh_draw> casters_;
    float slope_bias_ = 0.0f, constant_bias_ = 0.0f;

    // On the GPU
    GpuBuffer rows_;
    uint32_t row_room_ = 0;
    GpuImage maps_picture_;
    VkFramebuffer maps_framebuffer_ = VK_NULL_HANDLE;
    Squares squares_;
    uint32_t map_count_ = 0;            // the maps of the frame that was written last
    bool maps_are_readable_ = false;    // the picture has been through a pass
};

}  // namespace
