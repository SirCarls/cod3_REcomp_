// A Vulkan loader that writes down every call (call_trace.h) and passes it on to the system's loader.
//
// It is built as libvulkan.so.1. The renderer opens the loader by that name when it starts, so a program is traced by
// putting this file's folder first in LD_LIBRARY_PATH; the renderer and the program are not changed:
//
//   VULKAN_TRACE=FILE              where the trace goes (without it nothing is written)
//   VULKAN_TRACE_TEXT=FIRST-LAST   the pieces whose calls are written out in full, to FILE.text
//   VULKAN_TRACE_DRAW=0            nothing is drawn: batches reach the GPU empty, with their fences and semaphores, and
//                                  no pipeline is really made.
//                                  For comparing calls only: what the program reads back (pixels, probes, counts) is
//                                  then whatever the memory held, which this loader cleared.
//   VULKAN_TRACE_REFUSE=N[:FIRST]  each Nth call that makes something fails, as with a graphics card whose memory is full;
//                                  the FIRST ones work, so that a start gets through and the game meets the failures
//   VULKAN_TRACE_WINDOW=N          the window changes all the time (made_up_window.h); N is the start number of its answers
//   VULKAN_TRACE_LOADER=FILE       the system's loader, when it is not where this was built for
#include <dlfcn.h>

#include <vector>

#include "call_trace.h"
#include "made_up_window.h"
#include "mapped_memory.h"
#include "render_pass_clears.h"

namespace {

CallTrace trace;
MappedMemory mapped_memory;
RenderPassClears render_pass_clears;
MadeUpWindow made_up_window;
PFN_vkGetInstanceProcAddr real_vkGetInstanceProcAddr;
PFN_vkGetDeviceProcAddr real_vkGetDeviceProcAddr;
VkInstance instance_in_use;
VkPhysicalDevice gpu_in_use;

// One traced function: its name, the function the renderer is given, and where the real one's address is kept.
struct TracedFunction {
    const char *name;
    PFN_vkVoidFunction traced;
    PFN_vkVoidFunction *real;
};

template <typename Function> Function instance_function(const char *name)
{
    return (Function)real_vkGetInstanceProcAddr(instance_in_use, name);
}

// Memory the program can map is cleared when it is made, so that what a program never wrote is the same in every run.
void clear_if_mappable(VkDevice device, VkDeviceMemory memory, const VkMemoryAllocateInfo &info)
{
    static const auto get_properties =
        instance_function<PFN_vkGetPhysicalDeviceMemoryProperties>("vkGetPhysicalDeviceMemoryProperties");
    static const auto map = (PFN_vkMapMemory)real_vkGetDeviceProcAddr(device, "vkMapMemory");
    static const auto unmap = (PFN_vkUnmapMemory)real_vkGetDeviceProcAddr(device, "vkUnmapMemory");
    VkPhysicalDeviceMemoryProperties properties;
    void *start;

    get_properties(gpu_in_use, &properties);
    if (!(properties.memoryTypes[info.memoryTypeIndex].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT))
        return;
    if (map(device, memory, 0, VK_WHOLE_SIZE, 0, &start) != VK_SUCCESS)
        return;
    memset(start, 0, (size_t)info.allocationSize);
    unmap(device, memory);
}

// ----- What a few calls need besides being written down; make_traced_calls.py says where each of these is called

void after_vkCreateInstance(const VkInstanceCreateInfo *, const VkAllocationCallbacks *, VkInstance *instance)
{
    instance_in_use = *instance;
    real_vkGetDeviceProcAddr = instance_function<PFN_vkGetDeviceProcAddr>("vkGetDeviceProcAddr");
}

void after_vkCreateDevice(VkPhysicalDevice gpu, const VkDeviceCreateInfo *, const VkAllocationCallbacks *, VkDevice *)
{
    gpu_in_use = gpu;
}

void after_vkAllocateMemory(VkDevice device, const VkMemoryAllocateInfo *info, const VkAllocationCallbacks *,
                            VkDeviceMemory *memory)
{
    mapped_memory.allocated(*memory, info->allocationSize);
    clear_if_mappable(device, *memory, *info);
}

void after_vkMapMemory(VkDevice, VkDeviceMemory memory, VkDeviceSize offset, VkDeviceSize size, VkMemoryMapFlags,
                       void **start)
{
    mapped_memory.mapped(memory, offset, size, *start);
}

void before_vkUnmapMemory(VkDevice, VkDeviceMemory memory) { mapped_memory.unmapped(memory, trace); }
void before_vkFreeMemory(VkDevice, VkDeviceMemory memory, const VkAllocationCallbacks *) { mapped_memory.freed(memory); }

void after_vkCreateBuffer(VkDevice, const VkBufferCreateInfo *info, const VkAllocationCallbacks *, VkBuffer *buffer)
{
    mapped_memory.buffer_made(*buffer, info->usage);
}

void after_vkBindBufferMemory(VkDevice, VkBuffer buffer, VkDeviceMemory memory, VkDeviceSize)
{
    mapped_memory.buffer_bound(buffer, memory);
}

void after_vkCreateRenderPass(VkDevice, const VkRenderPassCreateInfo *info, const VkAllocationCallbacks *,
                              VkRenderPass *pass)
{
    render_pass_clears.made(*pass, *info);
}

void end_vkQueueSubmit() { trace.end_piece("a batch"); }

bool drawing()
{
    static const char *const asked = getenv("VULKAN_TRACE_DRAW");

    return !asked || strcmp(asked, "0") != 0;
}

// The real vkQueueSubmit, or with VULKAN_TRACE_DRAW=0 the same batches without their command buffers. What the GPU will
// read is written down first: from then on the program may be writing the next frame.
VkResult submit(PFN_vkQueueSubmit real, VkQueue queue, uint32_t count, const VkSubmitInfo *batches, VkFence fence)
{
    mapped_memory.write_contents(trace);
    if (drawing())
        return real(queue, count, batches, fence);

    std::vector<VkSubmitInfo> empty_batches(batches, batches + count);

    for (VkSubmitInfo &batch : empty_batches)
        batch.commandBufferCount = 0;
    return real(queue, count, empty_batches.data(), fence);
}

// A wait of no time asks whether the GPU is done, and the answer would depend on how fast this machine is. Here every
// third question is answered "not yet" and the others wait until it is, so each run gets the same answers.
VkResult wait_for_fences(PFN_vkWaitForFences real, VkDevice device, uint32_t count, const VkFence *fences, VkBool32 all,
                         uint64_t at_most_ns)
{
    static const uint64_t TEN_SECONDS = 10000000000u;       // (for a fence that nothing was submitted with)
    static unsigned long questions = 0;

    if (at_most_ns)
        return real(device, count, fences, all, at_most_ns);
    return ++questions % 3 == 0 ? VK_TIMEOUT : real(device, count, fences, all, TEN_SECONDS);
}

// Whether this call that makes something is one to fail (VULKAN_TRACE_REFUSE).
bool refuses()
{
    static const char *const asked = getenv("VULKAN_TRACE_REFUSE");
    static const char *const first = asked ? strchr(asked, ':') : nullptr;
    static const unsigned long every = asked ? strtoul(asked, nullptr, 10) : 0;
    static const unsigned long working = first ? strtoul(first + 1, nullptr, 10) : 0;
    static unsigned long calls = 0;

    return every && ++calls > working && (calls - working) % every == 0;
}

// Pipelines are half of a program's time here: a software driver compiles their shaders. Where nothing is drawn none is
// used, so the program gets made-up ones that the driver never sees.
VkResult make_pipelines(PFN_vkCreateGraphicsPipelines real, VkDevice device, VkPipelineCache cache, uint32_t count,
                        const VkGraphicsPipelineCreateInfo *infos, const VkAllocationCallbacks *allocator,
                        VkPipeline *pipelines)
{
    static uint64_t made_up = 0;

    if (drawing())
        return real(device, cache, count, infos, allocator, pipelines);
    for (uint32_t i = 0; i < count; i++)
        pipelines[i] = (VkPipeline)++made_up;
    return VK_SUCCESS;
}

void bind_pipeline(PFN_vkCmdBindPipeline real, VkCommandBuffer commands, VkPipelineBindPoint point, VkPipeline pipeline)
{
    if (drawing())
        real(commands, point, pipeline);
}

void destroy_pipeline(PFN_vkDestroyPipeline real, VkDevice device, VkPipeline pipeline,
                      const VkAllocationCallbacks *allocator)
{
    if (drawing())
        real(device, pipeline, allocator);
}

#include "traced_calls.inc"

// ----- The structures make_traced_calls.py leaves to be written by hand

// Of the three arrays of a descriptor write the kind of descriptor says which one counts.
void write_members(const VkWriteDescriptorSet &from)
{
    trace.handle("dstSet", "VkDescriptorSet", (uint64_t)from.dstSet);
    trace.number("dstBinding", from.dstBinding);
    trace.number("dstArrayElement", from.dstArrayElement);
    trace.number("descriptorType", (unsigned long long)from.descriptorType);
    for (uint32_t i = 0; i < from.descriptorCount; i++) {
        switch (from.descriptorType) {
        case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
        case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:
        case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC:
        case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC:
            trace.open("buffer");
            write_members(from.pBufferInfo[i]);
            trace.close();
            break;
        case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:
        case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
            trace.handle("view", "VkBufferView", (uint64_t)from.pTexelBufferView[i]);
            break;
        default:
            trace.open("image");
            write_members(from.pImageInfo[i]);
            trace.close();
        }
    }
}

void write_members(const VkRenderPassBeginInfo &from)
{
    write_next(from.pNext);
    trace.handle("renderPass", "VkRenderPass", (uint64_t)from.renderPass);
    trace.handle("framebuffer", "VkFramebuffer", (uint64_t)from.framebuffer);
    trace.open("renderArea");
    write_members(from.renderArea);
    trace.close();
    for (uint32_t i = 0; i < from.clearValueCount; i++) {
        const VkClearValue &value = from.pClearValues[i];

        switch (render_pass_clears.use(from.renderPass, i)) {
        case RenderPassClears::COLOR:
            trace.bytes("color", &value.color, sizeof value.color);
            break;
        case RenderPassClears::DEPTH_AND_STENCIL:
            trace.real("depth", value.depthStencil.depth);
            trace.number("stencil", value.depthStencil.stencil);
            break;
        case RenderPassClears::NOTHING:
            trace.none("clear");
        }
    }
}

// ----- Giving the renderer the traced functions

const TracedFunction *find_traced(const char *name)
{
    for (const TracedFunction &function : TRACED_FUNCTIONS)
        if (!strcmp(function.name, name))
            return &function;
    return nullptr;
}

// The traced version of a function the real loader has; a function that is not in the list goes by untraced.
PFN_vkVoidFunction traced_or_real(const char *name, PFN_vkVoidFunction real)
{
    const TracedFunction *function = find_traced(name);

    if (!function || !real)
        return real;
    *function->real = real;
    return function->traced;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL give_device_function(VkDevice device, const char *name)
{
    return traced_or_real(name, real_vkGetDeviceProcAddr(device, name));
}

bool open_real_loader()
{
    const char *path = getenv("VULKAN_TRACE_LOADER");
    void *library = dlopen(path ? path : SYSTEM_VULKAN_LOADER, RTLD_NOW | RTLD_LOCAL);

    if (!library) {
        fprintf(stderr, "tracing_loader: %s\n", dlerror());
        return false;
    }
    real_vkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)dlsym(library, "vkGetInstanceProcAddr");
    return real_vkGetInstanceProcAddr != nullptr;
}

}  // namespace

extern "C" __attribute__((visibility("default"))) VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL
vkGetInstanceProcAddr(VkInstance instance, const char *name)
{
    static const bool opened = open_real_loader();

    if (!opened)
        return nullptr;
    if (!strcmp(name, "vkGetInstanceProcAddr"))
        return (PFN_vkVoidFunction)&vkGetInstanceProcAddr;
    if (!strcmp(name, "vkGetDeviceProcAddr"))
        return real_vkGetDeviceProcAddr ? (PFN_vkVoidFunction)&give_device_function : nullptr;
    return traced_or_real(name, real_vkGetInstanceProcAddr(instance, name));
}
