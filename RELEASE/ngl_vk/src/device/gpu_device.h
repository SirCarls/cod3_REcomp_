// The graphics device: Vulkan's instance, the GPU, the device with its one queue, and what is made straight from
// the device (buffers, images, shader modules).
//
// There are two kinds, chosen by how a game starts the renderer:
//   - the renderer's own (ngl_vk_init): make_instance(), choose_gpu(), make_device(), and at the end
//     destroy_device() and destroy_instance();
//   - a borrowed one (ngl_vk_init_on_device: Call of Duty 3's, the SDK presenter's): borrow(). It is left to its
//     owner at the end, and its queue, which the owner uses too, is only touched while the owner's lock is held.
//
// Everything here is of one start: ngl_vk_shutdown clears it (destroy_instance()).
#pragma once

#include <stdint.h>

#include "../probes/device_loss_probe.h"
#include "../vulkan_types.h"
#include "gpu_buffer.h"
#include "gpu_image.h"
#include "ngl_vk.h"
#include "startup_log.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class GpuDevice {
public:
    // The longest the renderer waits for the GPU, 5 s: work that takes longer has hung.
    static constexpr unsigned long long LONGEST_WAIT_NS = 5000000000ull;

    // The device features the renderer can use. Asked for: what a device of its own should turn on. features():
    // what the device in use has on.
    struct Features {
        bool anisotropy = false;        // samplerAnisotropy: samplers that take several samples along a slope
        bool exact_counts = false;      // occlusionQueryPrecise: the effect layer's samples counted exactly;
                                        // without it a count may only say "some"
        bool block_textures = false;    // textureCompressionBC, on a GPU that can also sample BC7
        bool fragment_stores = false;   // fragmentStoresAndAtomics: the one-pixel depth probe (a debug aid)
    };

    // How the owner of a borrowed device shares its queue: the queue lock() returns is used until unlock().
    struct QueueOwner {
        ngl_vk_queue_lock lock = nullptr;
        ngl_vk_queue_unlock unlock = nullptr;
        void *user = nullptr;           // handed to both
    };

    constexpr explicit GpuDevice(DeviceLossProbe &loss_probe) : loss_probe_(&loss_probe) {}

    // ----- A device of the renderer's own, in this order

    // The Vulkan instance, with the window system's extensions (none: 0).
    VkResult make_instance(const char *const *extensions, uint32_t extension_count);

    // The GPU to draw on: a discrete one first, then an integrated one, then anything (a software renderer), with a
    // queue that can draw and, when there is a surface, show on it. 0; 1 when no GPU can; -1 when Vulkan could not
    // list the GPUs (said on stderr).
    int choose_gpu(VkSurfaceKHR surface);

    // The device and its queue, with those of the asked-for features on that the GPU has; shows_in_a_window: with
    // the swapchain's extension. 0, or -1.
    int make_device(const Features &asked, bool shows_in_a_window, StartupLog &startup_log);

    // ----- Or a borrowed one

    // features: what its owner turned on and the game asked for.
    void borrow(VkInstance instance, VkPhysicalDevice gpu, VkDevice device, uint32_t queue_family,
                uint32_t queue_index, const QueueOwner &owner, const Features &features);

    // ----- The end: the device, then the instance (a window's surface goes between the two). Both leave a borrowed
    // one to its owner. After destroy_instance() nothing of this start is known any more.
    void destroy_device();
    void destroy_instance();

    // ----- What the device is

    VkInstance instance() const { return instance_; }
    VkPhysicalDevice physical_device() const { return physical_device_; }
    VkDevice device() const { return device_; }     // VK_NULL_HANDLE: the renderer has not started
    VkQueue queue() const { return queue_; }
    uint32_t queue_family() const { return queue_family_; }
    bool is_borrowed() const { return is_borrowed_; }
    const Features &features() const { return features_; }
    const char *name() const { return name_; }      // the GPU's; "" before the start

    // Every feature the device has on, as its owner says (ngl_vk_set_device_features), for a lower layer that draws
    // on it with its own pipelines (ngl_vk_backend).
    const VkPhysicalDeviceFeatures &enabled_features() const { return enabled_features_; }
    void set_enabled_features(const VkPhysicalDeviceFeatures &features) { enabled_features_ = features; }

    // Which GPU is preferred, by its type (higher first). One rule for choose_gpu() and ngl_vk_query_target_limit,
    // so the GPU asked before the start is the one the start picks.
    static int preference_of(VkPhysicalDeviceType type);
    // Whether a GPU's device can have this extension.
    static bool has_extension(VkPhysicalDevice gpu, const char *name);

    // ----- The queue

    // Submits one batch; fence: signalled when the GPU has done it.
    VkResult submit(const VkSubmitInfo &batch, VkFence fence);
    // Waits until the GPU has done all of the renderer's work.
    void wait_until_idle();
    // Lets the device-loss probe say what it knows when a call's result was VK_ERROR_DEVICE_LOST. where: the call.
    void report_if_lost(VkResult result, const char *where) const;

    // ----- Things made from the device (gpu_device_resources.cpp). All of these return 0 when it is made and -1
    // when it is not. What was made before a later step failed is left in the caller's buffer or image, to be
    // destroyed with everything else.

    // A memory type among type_bits that has all of the wanted properties.
    int find_memory(uint32_t type_bits, VkMemoryPropertyFlags wanted, uint32_t *index) const;

    // A buffer in memory the host can see, mapped.
    int make_host_buffer(VkDeviceSize size, VkBufferUsageFlags usage, GpuBuffer *buffer) const;
    // The same for a buffer the host reads: in memory the host also caches, when there is some. (Uncached memory
    // takes a bus trip for every read, a third of a second for a 1280x720 picture read byte by byte, side122.)
    int make_host_buffer_to_read(VkDeviceSize size, VkBufferUsageFlags usage, GpuBuffer *buffer) const;
    // side220: a buffer in the GPU's own memory, filled by copies (so a transfer destination too). Nothing is left
    // behind when the GPU has no such memory, or none left.
    int make_device_buffer(VkDeviceSize size, VkBufferUsageFlags usage, GpuBuffer *buffer) const;

    // A 2D image of `levels` levels, in the GPU's own memory when it has some, and a view of it.
    int make_image(uint32_t width, uint32_t height, uint32_t levels, VkFormat format, VkImageUsageFlags usage,
                   GpuImage *image) const;
    // rn34: the same for a cube: six square layers, viewed as a cube.
    int make_cube(uint32_t size, uint32_t levels, VkFormat format, VkImageUsageFlags usage, GpuImage *image) const;

    // Nothing of it is left. (One that was never made, or only in part, is no harm.)
    void destroy(GpuBuffer *buffer) const;
    void destroy(GpuImage *image) const;

    // The same three for the parts that aren't classes yet, which keep the handles of a buffer or an image apart.
    int make_host_buffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer *buffer, VkDeviceMemory *memory,
                         void **mapped) const;
    int make_host_buffer_to_read(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer *buffer,
                                 VkDeviceMemory *memory, void **mapped) const;
    int make_image(uint32_t width, uint32_t height, uint32_t levels, VkFormat format, VkImageUsageFlags usage,
                   VkImage *image, VkDeviceMemory *memory, VkImageView *view) const;

    int make_shader(const uint32_t *code, size_t bytes, VkShaderModule *module) const;

    // (These two leave it to the caller to say that one couldn't be made.)
    // A render pass that draws into one color image, which is in COLOR_ATTACHMENT_OPTIMAL before it and after it. It
    // waits for nothing and nothing waits for it: the barriers around it do that. old_contents: what becomes of them.
    VkResult make_color_pass(VkFormat format, VkAttachmentLoadOp old_contents, VkRenderPass *render_pass) const;
    // One image as what a render pass of one image draws into.
    VkResult make_framebuffer(VkRenderPass render_pass, VkImageView view, VkExtent2D size,
                              VkFramebuffer *framebuffer) const;

    // Points one combined image sampler of a set at a view (nothing when the set or the view isn't made).
    // [rexglue-native thread2] 2026-11-24: the pointing of each set at an image sized from the target goes through
    // here, so the start and ngl_vk_set_target_size point them the same way.
    void point_image(VkDescriptorSet set, uint32_t binding, VkSampler sampler, VkImageView view,
                     VkImageLayout layout) const;

    // [acct2-bro] 2026-11-23 c3camo v2: whether the GPU samples this format with linear filtering in optimal tiling
    // (and, on Vulkan 1.1 and later, can copy into it), as ngl_vk_texture_blocks' images need.
    bool can_sample_blocks(VkFormat format) const;
    // The most samples its anisotropic filtering can take. (Whether the device has that switched on: features().)
    float highest_anisotropy() const;

private:
    enum class ImageShape { flat, cube };
    int make_mapped_buffer(VkDeviceSize size, VkBufferUsageFlags usage, bool host_reads_it, GpuBuffer *buffer) const;
    int make_shaped_image(ImageShape shape, uint32_t width, uint32_t height, uint32_t levels, VkFormat format,
                          VkImageUsageFlags usage, GpuImage *image) const;

    DeviceLossProbe *loss_probe_;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    uint32_t queue_family_ = 0;
    bool is_borrowed_ = false;
    QueueOwner queue_owner_;            // of a borrowed device's queue
    Features features_;
    VkPhysicalDeviceFeatures enabled_features_ = {};
    char name_[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE] = "";
};

}  // namespace
