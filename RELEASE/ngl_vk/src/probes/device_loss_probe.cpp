#include "device_loss_probe.h"

#include <stdio.h>
#include <string.h>

#include "../device/gpu_device.h"
#include "../ngl_vk_functions.h"

namespace {

static const char VALIDATION_LAYER[] = "VK_LAYER_KHRONOS_validation";

// Whether a device about to be made asks for this extension.
static bool asks_for(const VkDeviceCreateInfo &info, const char *extension)
{
    for (uint32_t i = 0; i < info.enabledExtensionCount; i++) {
        if (!strcmp(info.ppEnabledExtensionNames[i], extension))
            return true;
    }
    return false;
}

VKAPI_ATTR VkBool32 VKAPI_CALL DeviceLossProbe::layer_message(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                              VkDebugUtilsMessageTypeFlagsEXT,
                                                              const VkDebugUtilsMessengerCallbackDataEXT *data,
                                                              void *probe)
{
    const uint32_t messages = ++((DeviceLossProbe *)probe)->messages_;

    if (messages <= MESSAGES_SHOWN && data && data->pMessage)
        fprintf(stderr, "[ngl_vk] validation (%s): %s\n",
                severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? "error"
                : severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT ? "warning" : "info",
                data->pMessage);
    return VK_FALSE;    // the call goes on, as without the layer
}

bool DeviceLossProbe::has_layer(const char *name)
{
    PFN_vkEnumerateInstanceLayerProperties list_layers =
        (PFN_vkEnumerateInstanceLayerProperties)vkGetInstanceProcAddr(VK_NULL_HANDLE,
                                                                     "vkEnumerateInstanceLayerProperties");
    VkLayerProperties layers[64];
    uint32_t count = 64;

    if (!list_layers || (list_layers(&count, layers) != VK_SUCCESS && count == 0))
        return false;
    for (uint32_t i = 0; i < count; i++) {
        if (!strcmp(layers[i].layerName, name))
            return true;
    }
    return false;
}

bool DeviceLossProbe::has_instance_extension(const char *layer, const char *name)
{
    PFN_vkEnumerateInstanceExtensionProperties list_extensions =
        (PFN_vkEnumerateInstanceExtensionProperties)vkGetInstanceProcAddr(VK_NULL_HANDLE,
                                                                         "vkEnumerateInstanceExtensionProperties");
    VkExtensionProperties extensions[128];
    uint32_t count = 128;

    if (!list_extensions || (list_extensions(layer, &count, extensions) != VK_SUCCESS && count == 0))
        return false;
    for (uint32_t i = 0; i < count; i++) {
        if (!strcmp(extensions[i].extensionName, name))
            return true;
    }
    return false;
}

void DeviceLossProbe::add_to_instance(VkInstanceCreateInfo *info, VkApplicationInfo *application)
{
    static const char *const layers[] = { VALIDATION_LAYER };
    static const VkValidationFeatureEnableEXT gpu_assisted_checks[] = { VK_VALIDATION_FEATURE_ENABLE_GPU_ASSISTED_EXT };
    uint32_t count = 0;

    // GPU-assisted checks and VK_EXT_device_fault want Vulkan 1.1 (the layer's GPU-AV; device_fault's
    // vkGetPhysicalDeviceFeatures2); the renderer itself calls only 1.0 functions.
    if (is_on(NGL_VK_F1_GPU_ASSISTED | NGL_VK_F1_DEVICE_FAULT))
        application->apiVersion = VK_API_VERSION_1_1;
    if (!is_on(NGL_VK_F1_VALIDATION))
        return;
    layer_named_ = gpu_assisted_ = false;
    if (!has_layer(VALIDATION_LAYER)) {
        layer_state_ = "not installed (the loader lists no VK_LAYER_KHRONOS_validation)";
        return;
    }
    for (uint32_t i = 0; i < info->enabledExtensionCount && count < MOST_INSTANCE_EXTENSIONS - 4; i++)
        instance_extensions_[count++] = info->ppEnabledExtensionNames[i];
    if (has_instance_extension(VALIDATION_LAYER, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) ||
        has_instance_extension(NULL, VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
        instance_extensions_[count++] = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
    if (is_on(NGL_VK_F1_GPU_ASSISTED) &&
        has_instance_extension(VALIDATION_LAYER, VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME)) {
        instance_extensions_[count++] = VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME;
        validation_features_ = VkValidationFeaturesEXT();
        validation_features_.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT;
        validation_features_.enabledValidationFeatureCount = 1;
        validation_features_.pEnabledValidationFeatures = gpu_assisted_checks;
        info->pNext = &validation_features_;
        gpu_assisted_ = true;
    }
    info->enabledLayerCount = 1;
    info->ppEnabledLayerNames = layers;
    info->enabledExtensionCount = count;
    info->ppEnabledExtensionNames = instance_extensions_;
    layer_named_ = true;
    layer_state_ = "named at vkCreateInstance";
}

void DeviceLossProbe::instance_made(VkInstance instance)
{
    VkDebugUtilsMessengerCreateInfoEXT info = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
    PFN_vkCreateDebugUtilsMessengerEXT create_messenger;

    instance_ = instance;
    if (!is_on(NGL_VK_F1_VALIDATION))
        return;
    // the loader refuses an instance whose named layer it can't load, so a made one with the layer has it
    fprintf(stderr, "[ngl_vk] F1 probe: validation layer loaded: %d (%s; GPU-assisted %s)\n", layer_named_ ? 1 : 0,
            layer_state_ ? layer_state_ : "not asked", gpu_assisted_ ? "on" : "off");
    if (!layer_named_)
        return;
    create_messenger =
        (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT");
    destroy_messenger_ =
        (PFN_vkDestroyDebugUtilsMessengerEXT)vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT");
    info.messageSeverity =
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                       VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    info.pfnUserCallback = layer_message;
    info.pUserData = this;
    if (!create_messenger || create_messenger(instance, &info, NULL, &messenger_) != VK_SUCCESS) {
        messenger_ = VK_NULL_HANDLE;
        fprintf(stderr, "[ngl_vk] F1 probe: no debug messenger: the layer's messages go to its own default (stdout)\n");
    }
}

void DeviceLossProbe::say_what_a_borrowed_device_lacks() const
{
    if (!switches_)
        return;
    fprintf(stderr, "[ngl_vk] F1 probe: on the window's device: the layer is the SDK's to load "
            "(vulkan_validation_enabled; the system %s VK_LAYER_KHRONOS_validation; its messages in the game's log as "
            "\"Vulkan Error ({ Validation }\"), device fault and checkpoints can't be turned on here "
            "(cod3_native_shared_device false gives ngl_vk its own device)\n",
            has_layer(VALIDATION_LAYER) ? "has" : "lacks");
}

void DeviceLossProbe::add_to_device(VkInstance instance, VkPhysicalDevice gpu, VkDeviceCreateInfo *info)
{
    uint32_t count = 0;

    if (!is_on(NGL_VK_F1_DEVICE_FAULT | NGL_VK_F1_CHECKPOINTS))
        return;
    for (uint32_t i = 0; i < info->enabledExtensionCount && count < MOST_DEVICE_EXTENSIONS - 2; i++)
        device_extensions_[count++] = info->ppEnabledExtensionNames[i];
    if (is_on(NGL_VK_F1_DEVICE_FAULT) && GpuDevice::has_extension(gpu, VK_EXT_DEVICE_FAULT_EXTENSION_NAME)) {
        PFN_vkGetPhysicalDeviceFeatures2 get_features =
            (PFN_vkGetPhysicalDeviceFeatures2)vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceFeatures2");
        VkPhysicalDeviceFeatures2 features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };

        fault_features_ = VkPhysicalDeviceFaultFeaturesEXT();
        fault_features_.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT;
        features.pNext = &fault_features_;
        if (get_features)
            get_features(gpu, &features);
        if (fault_features_.deviceFault) {
            fault_features_.pNext = (void *)info->pNext;
            fault_features_.deviceFaultVendorBinary = VK_FALSE;     // (the report's text and codes are enough)
            info->pNext = &fault_features_;
            device_extensions_[count++] = VK_EXT_DEVICE_FAULT_EXTENSION_NAME;
        }
    }
    if (is_on(NGL_VK_F1_CHECKPOINTS) &&
        GpuDevice::has_extension(gpu, VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME))
        device_extensions_[count++] = VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME;
    info->enabledExtensionCount = count;
    info->ppEnabledExtensionNames = device_extensions_;
}

void DeviceLossProbe::device_made(VkDevice device, const VkDeviceCreateInfo &info)
{
    if (!is_on(NGL_VK_F1_DEVICE_FAULT | NGL_VK_F1_CHECKPOINTS))
        return;
    if (asks_for(info, VK_EXT_DEVICE_FAULT_EXTENSION_NAME))
        get_fault_ = (PFN_vkGetDeviceFaultInfoEXT)vkGetDeviceProcAddr(device, "vkGetDeviceFaultInfoEXT");
    if (asks_for(info, VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME)) {
        set_checkpoint_ = (PFN_vkCmdSetCheckpointNV)vkGetDeviceProcAddr(device, "vkCmdSetCheckpointNV");
        get_checkpoints_ =
            (PFN_vkGetQueueCheckpointDataNV)vkGetDeviceProcAddr(device, "vkGetQueueCheckpointDataNV");
        if (!get_checkpoints_)
            set_checkpoint_ = nullptr;
    }
    fprintf(stderr, "[ngl_vk] F1 probe: device fault report %s, checkpoints %s\n",
            get_fault_ ? "on" : is_on(NGL_VK_F1_DEVICE_FAULT) ? "not on this GPU" : "not asked",
            set_checkpoint_ ? "on" : is_on(NGL_VK_F1_CHECKPOINTS) ? "not on this GPU" : "not asked");
}

void DeviceLossProbe::destroy()
{
    if (messenger_ && destroy_messenger_)
        destroy_messenger_(instance_, messenger_, NULL);
    if (switches_)
        fprintf(stderr, "[ngl_vk] F1 probe: done: %u validation messages, multisampled frames %u\n", messages_.load(),
                multisampled_frames_);
    instance_ = VK_NULL_HANDLE;
    layer_named_ = gpu_assisted_ = false;
    layer_state_ = nullptr;
    messenger_ = VK_NULL_HANDLE;
    destroy_messenger_ = nullptr;
    messages_ = 0;
    get_fault_ = nullptr;
    set_checkpoint_ = nullptr;
    get_checkpoints_ = nullptr;
    multisampled_frames_ = 0;
    grass_twin_in_use_ = false;
    loss_reported_ = false;
}

void DeviceLossProbe::set_checkpoint(VkCommandBuffer commands, Mark what, uint32_t which)
{
    if (set_checkpoint_)
        set_checkpoint_(commands, (void *)(uintptr_t)((uint32_t)what << 28 | (multisampled_frames_ & 0xFFFu) << 16 |
                                                      (which & 0xFFFFu)));
}

void DeviceLossProbe::multisampled_half_begins(VkCommandBuffer commands)
{
    multisampled_frames_++;
    set_checkpoint(commands, Mark::first_half, 0);
}

void DeviceLossProbe::grass_patch(VkCommandBuffer commands, uint32_t view, uint32_t patch)
{
    set_checkpoint(commands, Mark::grass, view << 12 | (patch & 0xFFFu));
}

void DeviceLossProbe::grass_done(VkCommandBuffer commands, uint32_t view)
{
    set_checkpoint(commands, Mark::grass_done, view);
}

const char *DeviceLossProbe::name_of(uint32_t mark)
{
    switch ((Mark)mark) {
    case Mark::first_half: return "multisampled half begun";
    case Mark::grass: return "grass twin draw (view << 12 | patch)";
    case Mark::grass_done: return "grass twin done (view)";
    }
    return "?";
}

void DeviceLossProbe::report_loss(const char *where, VkDevice device, VkQueue queue)
{
    if (!switches_ || loss_reported_)
        return;
    loss_reported_ = true;
    fprintf(stderr, "[ngl_vk] F1 probe: device lost (%s), multisampled frame %u, grass twin %s, validation messages "
            "%u\n", where, multisampled_frames_, grass_twin_in_use_ ? "in use" : "not in use", messages_.load());
    if (get_fault_)
        report_fault(device);
    if (get_checkpoints_ && queue)
        report_checkpoints(queue);
}

void DeviceLossProbe::report_fault(VkDevice device)
{
    VkDeviceFaultCountsEXT counts = { VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT };
    VkDeviceFaultInfoEXT info = { VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT };
    VkDeviceFaultAddressInfoEXT addresses[FAULT_ENTRIES_SHOWN];
    VkDeviceFaultVendorInfoEXT vendor_entries[FAULT_ENTRIES_SHOWN];
    VkResult result = get_fault_(device, &counts, NULL);

    if (result == VK_SUCCESS || result == VK_INCOMPLETE) {
        fprintf(stderr, "[ngl_vk] F1 probe: fault report: %u addresses, %u vendor entries\n", counts.addressInfoCount,
                counts.vendorInfoCount);
        if (counts.addressInfoCount > FAULT_ENTRIES_SHOWN)
            counts.addressInfoCount = FAULT_ENTRIES_SHOWN;
        if (counts.vendorInfoCount > FAULT_ENTRIES_SHOWN)
            counts.vendorInfoCount = FAULT_ENTRIES_SHOWN;
        counts.vendorBinarySize = 0;
        info.pAddressInfos = addresses;
        info.pVendorInfos = vendor_entries;
        result = get_fault_(device, &counts, &info);
    }
    if (result != VK_SUCCESS && result != VK_INCOMPLETE) {
        fprintf(stderr, "[ngl_vk] F1 probe: vkGetDeviceFaultInfoEXT failed (%d)\n", (int)result);
        return;
    }
    fprintf(stderr, "[ngl_vk] F1 probe: fault: %s\n", info.description);
    for (uint32_t i = 0; i < counts.addressInfoCount; i++)
        fprintf(stderr, "[ngl_vk] F1 probe: fault address %u: type %d, 0x%016llx (+-0x%llx)\n", i,
                (int)addresses[i].addressType, (unsigned long long)addresses[i].reportedAddress,
                (unsigned long long)addresses[i].addressPrecision);
    for (uint32_t i = 0; i < counts.vendorInfoCount; i++)
        fprintf(stderr, "[ngl_vk] F1 probe: fault vendor %u: %s (code 0x%llx, data 0x%llx)\n", i,
                vendor_entries[i].description, (unsigned long long)vendor_entries[i].vendorFaultCode,
                (unsigned long long)vendor_entries[i].vendorFaultData);
}

void DeviceLossProbe::report_checkpoints(VkQueue queue)
{
    VkCheckpointDataNV reached[CHECKPOINTS_SHOWN];
    uint32_t count = CHECKPOINTS_SHOWN;

    for (VkCheckpointDataNV &checkpoint : reached) {
        checkpoint.sType = VK_STRUCTURE_TYPE_CHECKPOINT_DATA_NV;
        checkpoint.pNext = NULL;
    }
    get_checkpoints_(queue, &count, reached);
    fprintf(stderr, "[ngl_vk] F1 probe: %u checkpoints\n", count);
    for (uint32_t i = 0; i < count && i < CHECKPOINTS_SHOWN; i++) {
        const uint32_t marker = (uint32_t)(uintptr_t)reached[i].pCheckpointMarker;

        fprintf(stderr, "[ngl_vk] F1 probe: checkpoint at stage 0x%x: %s, frame %u, %u (0x%04x)\n",
                (unsigned)reached[i].stage, name_of(marker >> 28), (marker >> 16) & 0xFFFu, marker & 0xFFFFu,
                marker & 0xFFFFu);
    }
}

}  // namespace
