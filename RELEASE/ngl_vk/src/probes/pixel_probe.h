// Every fragment that lands on one pixel of the picture, noted down by the shaders for whoever hunts a flickering or
// missing surface (ngl_vk.h, ngl_vk_debug_zprobe and ngl_vk_zprobe_results; a debug aid, off unless a game asks).
//
// [rexglue-native thread2] 2026-12-01 weapon-p1. While it is on, the mesh pipelines and their MSAA twins are their
// probe builds (NGL_VK_ZPROBE in mesh.frag; a gun with a camo isn't noted down), changed at the start of a draw as the
// depth convention is (apply_reversed_depth). They write into one host-visible, coherent buffer: a header (the pixel, the count, the room)
// and a record a fragment. The host writes the header as a frame starts recording (LastFrame::finish has waited for the
// frame before, the buffer's only other user), a barrier at the frame's end makes the shaders' writes visible to the
// host, and LastFrame::finish copies them out once that frame's fence has signalled. The buffer is made at the first
// turn on and kept until shutdown (128 KiB); binding 4 of every shadow set points at it from then on.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_buffer.h"
#include "../device/gpu_device.h"
#include "../vulkan_types.h"
#include "ngl_vk.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class PixelProbe {
public:
    constexpr PixelProbe(GpuDevice &gpu, FrameCommands &commands) : gpu_(gpu), commands_(commands) {}
    // At ngl_vk_shutdown, with the GPU idle and the device still there. What the game asked for stays.
    void destroy();

    // ----- What the game calls

    // From the next draw on: note the fragments of the target's pixel (x, y), or don't. borrowed_device_stores: the
    // borrowed device in use can store from fragment shaders (fragmentStoresAndAtomics), as its owner says.
    void ask(bool on, uint32_t x, uint32_t y, bool borrowed_device_stores);
    // Asked for before the start, a device of the renderer's own turns that feature on.
    bool was_asked_before_start() const { return asked_before_start_; }
    // The newest finished frame's records; gives how many were copied. fragments: how many the GPU counted.
    uint32_t results(ngl_vk_zprobe_record *records, uint32_t at_most, uint32_t *fragments, uint64_t *frame) const;

    // ----- Which builds the pipelines are

    // The pipelines in use are the probe's builds.
    bool in_use() const { return in_use_; }
    void set_in_use(bool in_use) { in_use_ = in_use; }
    // They should be: it is asked for and this device can run them (said once when it can't).
    bool should_be_in_use();
    // The change to its builds failed: it stays as it was, or off.
    void go_on_as_before(bool was_in_use) { in_use_ = wanted_ = was_in_use; }
    void stay_off() { wanted_ = false; }

    // ----- The buffer

    bool has_buffer() const { return buffer_.handle != VK_NULL_HANDLE; }
    // 0, or -1 (said on stderr). Every shadow set made so far must be pointed at it afterwards.
    int make_buffer();
    // Points a shadow set's binding 4 at the buffer; nothing without a buffer or a set. No frame may be using the set.
    void point(VkDescriptorSet shadow_set) const;

    // ----- What a frame does

    // Recording starts (frame: its number).
    void begin_frame(uint64_t frame);
    // Before its commands end, outside any render pass.
    void end_frame() const;
    // The GPU has done the submitted frame.
    void frame_finished();

private:
    // The buffer as the shaders have it (mesh.frag, buffer ZProbe).
    struct Header {
        uint32_t pixel[2];
        uint32_t fragments;     // counted by the shaders, past the room too
        uint32_t room;
    };
    struct Record {
        uint32_t kind_and_samples;      // the kind in the lowest 8 bits, the samples covered in the next 8
        uint32_t flags;
        float depth, inverse_w;
        uint32_t tint;
        float where[3];
    };
    static_assert(sizeof(Header) == 16 && sizeof(Record) == 32, "as the shaders' uvec4s");
    struct Contents {
        Header header;
        Record records[NGL_VK_ZPROBE_RECORDS];
    };

    bool device_can_store() const;

    GpuDevice &gpu_;
    FrameCommands &commands_;

    bool wanted_ = false, in_use_ = false;
    uint32_t pixel_[2] = {};
    bool borrowed_device_stores_ = false;
    bool asked_before_start_ = false;
    bool said_device_cannot_ = false;

    GpuBuffer buffer_;
    Contents *contents_ = nullptr;      // the same, where the CPU sees it

    bool frame_notes_ = false;          // the frame being made or on the GPU notes fragments (its header is written)
    uint64_t noting_frame_ = 0;         // its number

    ngl_vk_zprobe_record *results_ = nullptr;   // room for NGL_VK_ZPROBE_RECORDS, made with the buffer
    uint32_t result_count_ = 0, result_fragments_ = 0;
    uint64_t result_frame_ = 0;
};

}  // namespace
