// The meshes: triangles a game hands over once and draws as often as it likes, by their numbers (ngl_vk_mesh).
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_device.h"
#include "geometry_buffers.h"
#include "mesh_numbers.h"
#include "ngl_vk.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class MeshStore {
public:
    constexpr MeshStore(GpuDevice &gpu, FrameCommands &commands, GeometryBuffers &geometry)
        : gpu_(gpu), commands_(commands), geometry_(geometry) {}
    // At ngl_vk_shutdown: a restart's meshes begin with number 1 again.
    void destroy() { numbers_.destroy(); }

    // A new mesh's number, from 1; 0 when there is no room for it.
    uint32_t make(const float *corners, uint32_t corner_count, const uint16_t *indices, uint32_t index_count);
    // Its number and its room go to a later mesh, once no frame that may draw it is on the GPU.
    void give_back(uint32_t mesh);
    // At the start of a frame's commands, with the last frame finished: what was given back and is no longer drawn is
    // free.
    void collect();
    // Every mesh, and the copies that wait for them.
    void forget_all();

    // The game may draw with this number. (Nothing comes of it when the mesh was given back.)
    bool has(uint32_t mesh) const { return mesh && mesh <= numbers_.highest(); }
    // Draws the mesh of this draw: all its triangles or as many indices as the draw says, with its own corners or
    // those the draw has for this frame. The buffers must be bound (GeometryBuffers::bind()).
    void draw(const ngl_vk_mesh_draw &draw, uint32_t instance) const;

    uint32_t corners_used() const { return numbers_.corners_used(); }
    void report(ngl_vk_mesh_counts *counts) const { numbers_.report(counts); }

private:
    GpuDevice &gpu_;
    FrameCommands &commands_;
    GeometryBuffers &geometry_;
    MeshNumbers numbers_{ GeometryBuffers::MESH_CORNERS, GeometryBuffers::INDICES };
};

}  // namespace
