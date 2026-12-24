// Finds out why a graphics device was lost (ngl_vk.h, ngl_vk_set_f1_probe): the validation layer with its messages on
// stderr, the driver's fault report, and markers in the commands that tell how far the GPU came.
//
// [rexglue-native thread2] 2026-12-01 tr7 F1 probe (PRIVATE, not for landing; FOLIAGE.md section 13). rn113a/b's
// multisampled grass twin lost the device (x243-x246) and nothing named why: x245's summary counted the layer's
// messages in stdout.txt, where the SDK's messenger never writes (its "Vulkan Error ({ Validation }" lines are in the
// game's log), and no fault report or checkpoint was ever asked for. Everything here is off unless a game asks for it
// before the start, so no other game and no default start sees a change. (The probe's grass twin itself: grass_twin.h.)
#pragma once

#include <atomic>

#include <stdint.h>

#include "../vulkan_types.h"
#include "ngl_vk.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class DeviceLossProbe {
public:
    // The switches (NGL_VK_F1_*, 0: none) of the next start; they stay across ngl_vk_shutdown.
    void set_switches(uint32_t switches) { switches_ = switches; }
    // Whether any of these switches is on.
    bool is_on(uint32_t switches) const { return (switches_ & switches) != 0u; }
    // How many of the descriptor sets that the GPU binds the checks keep for themselves (the GPU-assisted ones: one).
    uint32_t sets_taken() const { return gpu_assisted_ ? 1u : 0u; }

    // ----- The start, on a device of the renderer's own. Without a switch none of these changes anything.

    // Adds what the switches need to an instance about to be made: the validation layer with its extensions, and Vulkan
    // 1.1. What is added stays valid until the next start.
    void add_to_instance(VkInstanceCreateInfo *info, VkApplicationInfo *application);
    // The instance is made: says whether the layer is there, and has its messages sent to stderr.
    void instance_made(VkInstance instance);
    // The same for a device about to be made, after the extensions it already asks for: the fault report's and the
    // checkpoints' extensions, when the GPU has them.
    void add_to_device(VkInstance instance, VkPhysicalDevice gpu, VkDeviceCreateInfo *info);
    // The device is made from info: finds the functions of those extensions.
    void device_made(VkDevice device, const VkDeviceCreateInfo &info);

    // ----- The start on a borrowed device

    // The instance and the device are their owner's: says what can't be asked for here, and why.
    void say_what_a_borrowed_device_lacks() const;

    // At ngl_vk_shutdown, with the instance still there. Only the switches are kept.
    void destroy();

    // ----- Markers (checkpoints) in the commands

    // The multisampled half of a frame begins.
    void multisampled_half_begins(VkCommandBuffer commands);
    // A patch of the grass twin is about to be drawn, and a view's last one has been.
    void grass_patch(VkCommandBuffer commands, uint32_t view, uint32_t patch);
    void grass_done(VkCommandBuffer commands, uint32_t view);

    // For the report: whether the grass twin is there.
    void set_grass_twin_in_use(bool in_use) { grass_twin_in_use_ = in_use; }

    // ----- The report

    // The device is lost: the fault report and the last markers the GPU reached, on stderr, once. where: the call that
    // found out.
    void report_loss(const char *where, VkDevice device, VkQueue queue);

private:
    static constexpr uint32_t MESSAGES_SHOWN = 400;     // the layer's messages written out; after that only counted
    static constexpr uint32_t FAULT_ENTRIES_SHOWN = 16; // address and vendor entries of a fault report
    static constexpr uint32_t CHECKPOINTS_SHOWN = 32;
    static constexpr uint32_t MOST_INSTANCE_EXTENSIONS = 24, MOST_DEVICE_EXTENSIONS = 8;

    // What a marker marks. The marker itself: this (the top 4 bits), the frame (12 bits), and the view and the patch
    // (16 bits).
    enum class Mark : uint32_t { first_half = 1, grass = 2, grass_done = 3 };
    static const char *name_of(uint32_t mark);
    void set_checkpoint(VkCommandBuffer commands, Mark what, uint32_t which);

    static bool has_layer(const char *name);
    // Of the loader itself (layer: NULL), or of a layer.
    static bool has_instance_extension(const char *layer, const char *name);
    static VKAPI_ATTR VkBool32 VKAPI_CALL layer_message(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                        VkDebugUtilsMessageTypeFlagsEXT types,
                                                        const VkDebugUtilsMessengerCallbackDataEXT *data, void *probe);
    void report_fault(VkDevice device);
    void report_checkpoints(VkQueue queue);

    uint32_t switches_ = 0;

    // The instance and its validation layer
    VkInstance instance_ = VK_NULL_HANDLE;
    const char *instance_extensions_[MOST_INSTANCE_EXTENSIONS] = {};
    VkValidationFeaturesEXT validation_features_ = {};
    bool layer_named_ = false;              // the instance was asked for with the layer by name
    bool gpu_assisted_ = false;             // and with its GPU-assisted checks
    const char *layer_state_ = nullptr;     // why the layer is there or not, for the line said once the instance is made
    VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
    PFN_vkDestroyDebugUtilsMessengerEXT destroy_messenger_ = nullptr;
    std::atomic<uint32_t> messages_{ 0 };   // so far, from any thread

    // The device's extensions
    const char *device_extensions_[MOST_DEVICE_EXTENSIONS] = {};
    VkPhysicalDeviceFaultFeaturesEXT fault_features_ = {};
    PFN_vkGetDeviceFaultInfoEXT get_fault_ = nullptr;               // NULL: the device can't report faults
    PFN_vkCmdSetCheckpointNV set_checkpoint_ = nullptr;             // NULL: it has no checkpoints
    PFN_vkGetQueueCheckpointDataNV get_checkpoints_ = nullptr;

    uint32_t multisampled_frames_ = 0;      // so far (the markers' frame)
    bool grass_twin_in_use_ = false;
    bool loss_reported_ = false;
};

}  // namespace
