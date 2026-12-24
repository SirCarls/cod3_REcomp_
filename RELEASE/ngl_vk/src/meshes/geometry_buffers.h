// The two buffers that the corners and the triangles (indices) of every mesh are in, and how they get there.
//
// side220: both are in the GPU's own memory. New geometry goes through a staging buffer of two halves. It waits in this
// frame's half, and the copies are recorded at the start of the frame's commands, before any draw (record_copies()).
// What comes after that goes into the other half, whose frame is done by then (LastFrame). When a half or its list of
// copies is full, what waits is copied at once.
//
// When the GPU's own memory has no room for them, or a game asks for it (ngl_vk_set_geometry_on_gpu(0), to compare),
// both are in memory the CPU sees instead, and are written directly.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_buffer.h"
#include "../device/gpu_device.h"
#include "../device/last_frame.h"
#include "../vulkan_types.h"
#include "ngl_vk.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class GeometryBuffers {
public:
    // The corners' buffer: 3.5 million corners for the meshes, and after them half a million for each of two frames'
    // own (FrameCorners).
    static constexpr uint32_t MESH_CORNERS = 7 << 19;
    static constexpr uint32_t FRAME_CORNERS = 1 << 19;
    // The indices' buffer: 16 million (32 MB).
    static constexpr uint32_t INDICES = 16 << 20;

    constexpr GeometryBuffers(GpuDevice &gpu, FrameCommands &commands, LastFrame &last_frame)
        : gpu_(gpu), commands_(commands), last_frame_(last_frame) {}

    // Asked for this start, before it.
    void keep_in_host_memory(bool on) { in_host_memory_ = on; }

    int make();     // 0, or -1 (said on stderr)
    bool are_made() const { return corners_.handle != VK_NULL_HANDLE; }
    // At ngl_vk_shutdown, with the GPU idle and the device still there.
    void destroy();
    // And at its end, whether there was a device or not: what was asked for this start.
    void forget_this_start() { in_host_memory_ = false; }

    // New geometry, `first` corners or indices into its buffer. false: a full staging half could not be copied.
    bool write_corners(uint32_t first, const float *corners, uint32_t count);
    bool write_indices(uint32_t first, const uint16_t *indices, uint32_t count);

    // What waits, into the frame's commands before its draws.
    void record_copies();
    // What waits was for meshes that have just been forgotten.
    void forget_copies();
    // How many bytes went through the staging buffer since this was last asked, and how often a full half was copied
    // at once.
    uint64_t take_counts(uint64_t *flushes);

    // Both buffers, for the draws recorded from here on.
    void bind() const;

private:
    static constexpr VkDeviceSize BYTES_PER_CORNER = NGL_VK_CORNER_FLOATS * sizeof(float);
    static constexpr VkDeviceSize HALF_BYTES = (VkDeviceSize)32 << 20;

    // Copies out of the staging buffer into one of the two buffers.
    struct Copies {
        static constexpr uint32_t MOST = 4096;      // in one half

        uint32_t count;
        VkBufferCopy list[MOST];
    };
    struct WaitingCopies {
        Copies corners, indices;
    };

    bool make_on_gpu();
    bool stage(Copies *copies, VkDeviceSize offset, const void *data, VkDeviceSize bytes);
    bool copy_waiting_now();

    GpuDevice &gpu_;
    FrameCommands &commands_;
    LastFrame &last_frame_;

    bool in_host_memory_ = false;
    GpuBuffer corners_, indices_;
    GpuBuffer staging_;                     // two halves; not made when the two are in memory the CPU sees
    WaitingCopies *waiting_ = nullptr;      // made with it
    uint32_t half_ = 0;                     // the half new geometry goes into, and the bytes used in it
    VkDeviceSize half_used_ = 0;
    uint64_t staged_bytes_ = 0, flushes_ = 0;       // since take_counts()
};

}  // namespace
