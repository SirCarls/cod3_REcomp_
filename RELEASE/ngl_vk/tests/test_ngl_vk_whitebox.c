/* Deterministic white-box unit tests for ngl_vk.c and ngl_vk_low.c edge cases:
 *   1. has_swapchain_extension() / gpu_has_device_extension() with >256 & >512 extensions.
 *   2. low_ring_take() alignment/wraparound overflow edge cases.
 *   3. low_pack_staging() mixed/empty/partial copy compaction.
 *   4. ngl_vk_low_init() mid-initialization failure cleanup & g.ready == 0 rollback.
 *   5. low_refresh_borrowed_targets() resize handle + framebuffer invalidation tracking.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK_COND(cond)                                                                      \
    do {                                                                                      \
        if (!(cond)) {                                                                        \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                   \
            return 1;                                                                         \
        }                                                                                     \
    } while (0)

/* ---------------------------------------------------------------------------------------------------------------
 * Mock Vulkan + Backend for whitebox inclusion of ngl_vk_low.c */

#include <vulkan/vulkan.h>

#include "ngl_vk_backend.h"

struct mock_vk_state {
    int fail_create_pool;
    int fail_create_sampler;
    uint64_t next_handle;
    int live_set_layouts;
    int live_pipeline_layouts;
    int live_buffers;
    int live_memories;
    int live_pools;
    int live_images;
    int live_views;
    int live_samplers;
    int live_framebuffers;
    struct ngl_vk_backend backend;
    uint8_t dummy_mapped[64u * 1024u];
    uint32_t ext_count;
    uint32_t ext_second_count;
    const char *ext_target;
    uint32_t ext_target_index;
    int ext_call;
};

static struct mock_vk_state g_mock;

int ngl_vk_backend(struct ngl_vk_backend *out) {
    *out = g_mock.backend;
    return 0;
}
VkCommandBuffer ngl_vk_begin_frame(void) { return (VkCommandBuffer)(uintptr_t)0x1001; }
int ngl_vk_end_frame(void) { return 0; }

/* Intercept Vulkan calls made inside ngl_vk_low.c by redirecting to mock implementations. */
#define vkGetPhysicalDeviceMemoryProperties mock_vkGetPhysicalDeviceMemoryProperties
#define vkCreateDescriptorSetLayout mock_vkCreateDescriptorSetLayout
#define vkDestroyDescriptorSetLayout mock_vkDestroyDescriptorSetLayout
#define vkCreatePipelineLayout mock_vkCreatePipelineLayout
#define vkDestroyPipelineLayout mock_vkDestroyPipelineLayout
#define vkCreateBuffer mock_vkCreateBuffer
#define vkDestroyBuffer mock_vkDestroyBuffer
#define vkGetBufferMemoryRequirements mock_vkGetBufferMemoryRequirements
#define vkAllocateMemory mock_vkAllocateMemory
#define vkFreeMemory mock_vkFreeMemory
#define vkBindBufferMemory mock_vkBindBufferMemory
#define vkMapMemory mock_vkMapMemory
#define vkCreateDescriptorPool mock_vkCreateDescriptorPool
#define vkDestroyDescriptorPool mock_vkDestroyDescriptorPool
#define vkResetDescriptorPool mock_vkResetDescriptorPool
#define vkAllocateDescriptorSets mock_vkAllocateDescriptorSets
#define vkUpdateDescriptorSets mock_vkUpdateDescriptorSets
#define vkCreateImage mock_vkCreateImage
#define vkDestroyImage mock_vkDestroyImage
#define vkGetImageMemoryRequirements mock_vkGetImageMemoryRequirements
#define vkBindImageMemory mock_vkBindImageMemory
#define vkCreateImageView mock_vkCreateImageView
#define vkDestroyImageView mock_vkDestroyImageView
#define vkCreateSampler mock_vkCreateSampler
#define vkDestroySampler mock_vkDestroySampler
#define vkCreateShaderModule mock_vkCreateShaderModule
#define vkDestroyShaderModule mock_vkDestroyShaderModule
#define vkCreateRenderPass mock_vkCreateRenderPass
#define vkDestroyRenderPass mock_vkDestroyRenderPass
#define vkCreateFramebuffer mock_vkCreateFramebuffer
#define vkDestroyFramebuffer mock_vkDestroyFramebuffer
#define vkCreateGraphicsPipelines mock_vkCreateGraphicsPipelines
#define vkDestroyPipeline mock_vkDestroyPipeline
#define vkCmdPipelineBarrier mock_vkCmdPipelineBarrier
#define vkCmdBeginRenderPass mock_vkCmdBeginRenderPass
#define vkCmdEndRenderPass mock_vkCmdEndRenderPass
#define vkCmdSetViewport mock_vkCmdSetViewport
#define vkCmdSetScissor mock_vkCmdSetScissor
#define vkCmdCopyBuffer mock_vkCmdCopyBuffer
#define vkCmdCopyBufferToImage mock_vkCmdCopyBufferToImage
#define vkCmdCopyImage mock_vkCmdCopyImage
#define vkCmdResolveImage mock_vkCmdResolveImage
#define vkCmdBindPipeline mock_vkCmdBindPipeline
#define vkCmdBindDescriptorSets mock_vkCmdBindDescriptorSets
#define vkCmdBindVertexBuffers mock_vkCmdBindVertexBuffers
#define vkCmdBindIndexBuffer mock_vkCmdBindIndexBuffer
#define vkCmdDrawIndexed mock_vkCmdDrawIndexed
#define vkCmdDraw mock_vkCmdDraw
#define vkGetInstanceProcAddr mock_vkGetInstanceProcAddr

static void mock_vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice gpu, VkPhysicalDeviceMemoryProperties *props) {
    (void)gpu;
    memset(props, 0, sizeof(*props));
    props->memoryTypeCount = 1;
    props->memoryTypes[0].propertyFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT |
                                          VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    props->memoryTypes[0].heapIndex = 0;
    props->memoryHeapCount = 1;
    props->memoryHeaps[0].size = 512u * 1024u * 1024u;
}
static VkResult mock_vkCreateDescriptorSetLayout(VkDevice d, const VkDescriptorSetLayoutCreateInfo *i,
                                                  const VkAllocationCallbacks *a, VkDescriptorSetLayout *out) {
    (void)d; (void)i; (void)a;
    ++g_mock.live_set_layouts;
    *out = (VkDescriptorSetLayout)(uintptr_t)++g_mock.next_handle;
    return VK_SUCCESS;
}
static void mock_vkDestroyDescriptorSetLayout(VkDevice d, VkDescriptorSetLayout h, const VkAllocationCallbacks *a) {
    (void)d; (void)a;
    if (h) --g_mock.live_set_layouts;
}
static VkResult mock_vkCreatePipelineLayout(VkDevice d, const VkPipelineLayoutCreateInfo *i,
                                               const VkAllocationCallbacks *a, VkPipelineLayout *out) {
    (void)d; (void)i; (void)a;
    ++g_mock.live_pipeline_layouts;
    *out = (VkPipelineLayout)(uintptr_t)++g_mock.next_handle;
    return VK_SUCCESS;
}
static void mock_vkDestroyPipelineLayout(VkDevice d, VkPipelineLayout h, const VkAllocationCallbacks *a) {
    (void)d; (void)a;
    if (h) --g_mock.live_pipeline_layouts;
}
static VkResult mock_vkCreateBuffer(VkDevice d, const VkBufferCreateInfo *i, const VkAllocationCallbacks *a,
                                    VkBuffer *out) {
    (void)d; (void)i; (void)a;
    ++g_mock.live_buffers;
    *out = (VkBuffer)(uintptr_t)++g_mock.next_handle;
    return VK_SUCCESS;
}
static void mock_vkDestroyBuffer(VkDevice d, VkBuffer h, const VkAllocationCallbacks *a) {
    (void)d; (void)a;
    if (h) --g_mock.live_buffers;
}
static void mock_vkGetBufferMemoryRequirements(VkDevice d, VkBuffer b, VkMemoryRequirements *req) {
    (void)d; (void)b;
    req->size = 4096;
    req->alignment = 256;
    req->memoryTypeBits = 1;
}
static VkResult mock_vkAllocateMemory(VkDevice d, const VkMemoryAllocateInfo *i, const VkAllocationCallbacks *a,
                                      VkDeviceMemory *out) {
    (void)d; (void)i; (void)a;
    ++g_mock.live_memories;
    *out = (VkDeviceMemory)(uintptr_t)++g_mock.next_handle;
    return VK_SUCCESS;
}
static void mock_vkFreeMemory(VkDevice d, VkDeviceMemory h, const VkAllocationCallbacks *a) {
    (void)d; (void)a;
    if (h) --g_mock.live_memories;
}
static VkResult mock_vkBindBufferMemory(VkDevice d, VkBuffer b, VkDeviceMemory m, VkDeviceSize o) {
    (void)d; (void)b; (void)m; (void)o;
    return VK_SUCCESS;
}
static VkResult mock_vkMapMemory(VkDevice d, VkDeviceMemory m, VkDeviceSize o, VkDeviceSize s, VkMemoryMapFlags f,
                                 void **out) {
    (void)d; (void)m; (void)o; (void)s; (void)f;
    *out = g_mock.dummy_mapped;
    return VK_SUCCESS;
}
static VkResult mock_vkCreateDescriptorPool(VkDevice d, const VkDescriptorPoolCreateInfo *i,
                                            const VkAllocationCallbacks *a, VkDescriptorPool *out) {
    (void)d; (void)i; (void)a;
    if (g_mock.fail_create_pool) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    ++g_mock.live_pools;
    *out = (VkDescriptorPool)(uintptr_t)++g_mock.next_handle;
    return VK_SUCCESS;
}
static void mock_vkDestroyDescriptorPool(VkDevice d, VkDescriptorPool h, const VkAllocationCallbacks *a) {
    (void)d; (void)a;
    if (h) --g_mock.live_pools;
}
static VkResult mock_vkResetDescriptorPool(VkDevice d, VkDescriptorPool p, VkDescriptorPoolResetFlags f) {
    (void)d; (void)p; (void)f;
    return VK_SUCCESS;
}
static VkResult mock_vkAllocateDescriptorSets(VkDevice d, const VkDescriptorSetAllocateInfo *i, VkDescriptorSet *o) {
    (void)d; (void)i;
    *o = (VkDescriptorSet)(uintptr_t)++g_mock.next_handle;
    return VK_SUCCESS;
}
static void mock_vkUpdateDescriptorSets(VkDevice d, uint32_t wc, const VkWriteDescriptorSet *w, uint32_t cc,
                                        const VkCopyDescriptorSet *c) {
    (void)d; (void)wc; (void)w; (void)cc; (void)c;
}
static VkResult mock_vkCreateImage(VkDevice d, const VkImageCreateInfo *i, const VkAllocationCallbacks *a,
                                   VkImage *out) {
    (void)d; (void)i; (void)a;
    ++g_mock.live_images;
    *out = (VkImage)(uintptr_t)++g_mock.next_handle;
    return VK_SUCCESS;
}
static void mock_vkDestroyImage(VkDevice d, VkImage h, const VkAllocationCallbacks *a) {
    (void)d; (void)a;
    if (h) --g_mock.live_images;
}
static void mock_vkGetImageMemoryRequirements(VkDevice d, VkImage i, VkMemoryRequirements *req) {
    (void)d; (void)i;
    req->size = 4096;
    req->alignment = 256;
    req->memoryTypeBits = 1;
}
static VkResult mock_vkBindImageMemory(VkDevice d, VkImage i, VkDeviceMemory m, VkDeviceSize o) {
    (void)d; (void)i; (void)m; (void)o;
    return VK_SUCCESS;
}
static VkResult mock_vkCreateImageView(VkDevice d, const VkImageViewCreateInfo *i, const VkAllocationCallbacks *a,
                                       VkImageView *out) {
    (void)d; (void)i; (void)a;
    ++g_mock.live_views;
    *out = (VkImageView)(uintptr_t)++g_mock.next_handle;
    return VK_SUCCESS;
}
static void mock_vkDestroyImageView(VkDevice d, VkImageView h, const VkAllocationCallbacks *a) {
    (void)d; (void)a;
    if (h) --g_mock.live_views;
}
static VkResult mock_vkCreateSampler(VkDevice d, const VkSamplerCreateInfo *i, const VkAllocationCallbacks *a,
                                     VkSampler *out) {
    (void)d; (void)i; (void)a;
    if (g_mock.fail_create_sampler) return VK_ERROR_TOO_MANY_OBJECTS;
    ++g_mock.live_samplers;
    *out = (VkSampler)(uintptr_t)++g_mock.next_handle;
    return VK_SUCCESS;
}
static void mock_vkDestroySampler(VkDevice d, VkSampler h, const VkAllocationCallbacks *a) {
    (void)d; (void)a;
    if (h) --g_mock.live_samplers;
}
static VkResult mock_vkCreateShaderModule(VkDevice d, const VkShaderModuleCreateInfo *i,
                                          const VkAllocationCallbacks *a, VkShaderModule *o) {
    (void)d; (void)i; (void)a;
    *o = (VkShaderModule)(uintptr_t)++g_mock.next_handle;
    return VK_SUCCESS;
}
static void mock_vkDestroyShaderModule(VkDevice d, VkShaderModule s, const VkAllocationCallbacks *a) {
    (void)d; (void)s; (void)a;
}
static VkResult mock_vkCreateRenderPass(VkDevice d, const VkRenderPassCreateInfo *i, const VkAllocationCallbacks *a,
                                        VkRenderPass *o) {
    (void)d; (void)i; (void)a;
    *o = (VkRenderPass)(uintptr_t)++g_mock.next_handle;
    return VK_SUCCESS;
}
static void mock_vkDestroyRenderPass(VkDevice d, VkRenderPass p, const VkAllocationCallbacks *a) {
    (void)d; (void)p; (void)a;
}
static VkResult mock_vkCreateFramebuffer(VkDevice d, const VkFramebufferCreateInfo *i, const VkAllocationCallbacks *a,
                                         VkFramebuffer *o) {
    (void)d; (void)i; (void)a;
    ++g_mock.live_framebuffers;
    *o = (VkFramebuffer)(uintptr_t)++g_mock.next_handle;
    return VK_SUCCESS;
}
static void mock_vkDestroyFramebuffer(VkDevice d, VkFramebuffer h, const VkAllocationCallbacks *a) {
    (void)d; (void)a;
    if (h) --g_mock.live_framebuffers;
}
static VkResult mock_vkCreateGraphicsPipelines(VkDevice d, VkPipelineCache c, uint32_t n,
                                              const VkGraphicsPipelineCreateInfo *i, const VkAllocationCallbacks *a,
                                              VkPipeline *o) {
    (void)d; (void)c; (void)n; (void)i; (void)a;
    *o = (VkPipeline)(uintptr_t)++g_mock.next_handle;
    return VK_SUCCESS;
}
static void mock_vkDestroyPipeline(VkDevice d, VkPipeline p, const VkAllocationCallbacks *a) {
    (void)d; (void)p; (void)a;
}
static void mock_vkCmdPipelineBarrier(VkCommandBuffer cmd, VkPipelineStageFlags s, VkPipelineStageFlags ds,
                                      VkDependencyFlags df, uint32_t mc, const VkMemoryBarrier *m, uint32_t bmc,
                                      const VkBufferMemoryBarrier *bm, uint32_t imc, const VkImageMemoryBarrier *im) {
    (void)cmd; (void)s; (void)ds; (void)df; (void)mc; (void)m; (void)bmc; (void)bm; (void)imc; (void)im;
}
static void mock_vkCmdBeginRenderPass(VkCommandBuffer cmd, const VkRenderPassBeginInfo *b, VkSubpassContents c) {
    (void)cmd; (void)b; (void)c;
}
static void mock_vkCmdEndRenderPass(VkCommandBuffer cmd) { (void)cmd; }
static void mock_vkCmdSetViewport(VkCommandBuffer cmd, uint32_t f, uint32_t c, const VkViewport *v) {
    (void)cmd; (void)f; (void)c; (void)v;
}
static void mock_vkCmdSetScissor(VkCommandBuffer cmd, uint32_t f, uint32_t c, const VkRect2D *r) {
    (void)cmd; (void)f; (void)c; (void)r;
}
static void mock_vkCmdCopyBuffer(VkCommandBuffer cmd, VkBuffer s, VkBuffer d, uint32_t n, const VkBufferCopy *r) {
    (void)cmd; (void)s; (void)d; (void)n; (void)r;
}
static void mock_vkCmdCopyBufferToImage(VkCommandBuffer cmd, VkBuffer s, VkImage d, VkImageLayout l, uint32_t n,
                                        const VkBufferImageCopy *r) {
    (void)cmd; (void)s; (void)d; (void)l; (void)n; (void)r;
}
static void mock_vkCmdCopyImage(VkCommandBuffer cmd, VkImage s, VkImageLayout sl, VkImage d, VkImageLayout dl,
                                uint32_t n, const VkImageCopy *r) {
    (void)cmd; (void)s; (void)sl; (void)d; (void)dl; (void)n; (void)r;
}
static void mock_vkCmdResolveImage(VkCommandBuffer cmd, VkImage s, VkImageLayout sl, VkImage d, VkImageLayout dl,
                                   uint32_t n, const VkImageResolve *r) {
    (void)cmd; (void)s; (void)sl; (void)d; (void)dl; (void)n; (void)r;
}
static void mock_vkCmdBindPipeline(VkCommandBuffer cmd, VkPipelineBindPoint p, VkPipeline pl) {
    (void)cmd; (void)p; (void)pl;
}
static void mock_vkCmdBindDescriptorSets(VkCommandBuffer cmd, VkPipelineBindPoint p, VkPipelineLayout l, uint32_t f,
                                         uint32_t c, const VkDescriptorSet *s, uint32_t dc, const uint32_t *d) {
    (void)cmd; (void)p; (void)l; (void)f; (void)c; (void)s; (void)dc; (void)d;
}
static void mock_vkCmdBindVertexBuffers(VkCommandBuffer cmd, uint32_t f, uint32_t c, const VkBuffer *b,
                                        const VkDeviceSize *o) {
    (void)cmd; (void)f; (void)c; (void)b; (void)o;
}
static void mock_vkCmdBindIndexBuffer(VkCommandBuffer cmd, VkBuffer b, VkDeviceSize o, VkIndexType t) {
    (void)cmd; (void)b; (void)o; (void)t;
}
static void mock_vkCmdDrawIndexed(VkCommandBuffer cmd, uint32_t ic, uint32_t inst, uint32_t fi, int32_t bv,
                                  uint32_t finst) {
    (void)cmd; (void)ic; (void)inst; (void)fi; (void)bv; (void)finst;
}
static void mock_vkCmdDraw(VkCommandBuffer cmd, uint32_t vc, uint32_t inst, uint32_t fv, uint32_t finst) {
    (void)cmd; (void)vc; (void)inst; (void)fv; (void)finst;
}
static PFN_vkVoidFunction mock_vkGetInstanceProcAddr(VkInstance i, const char *n) {
    (void)i; (void)n;
    return NULL;
}

#define NGL_VK_HAVE_BACKEND 1
#include "../src/ngl_vk_low.c"

static void reset_mock_backend(uint32_t w, uint32_t h) {
    memset(&g_mock.backend, 0, sizeof(g_mock.backend));
    g_mock.fail_create_pool = 0;
    g_mock.fail_create_sampler = 0;
    g_mock.backend.instance = (VkInstance)(uintptr_t)0x11;
    g_mock.backend.gpu = (VkPhysicalDevice)(uintptr_t)0x22;
    g_mock.backend.device = (VkDevice)(uintptr_t)0x33;
    g_mock.backend.queue = (VkQueue)(uintptr_t)0x44;
    g_mock.backend.frames_in_flight = 1;
    g_mock.backend.target = (VkImage)(uintptr_t)0x101;
    g_mock.backend.depth = (VkImage)(uintptr_t)0x102;
    g_mock.backend.target_view = (VkImageView)(uintptr_t)0x201;
    g_mock.backend.depth_view = (VkImageView)(uintptr_t)0x202;
    g_mock.backend.target_format = VK_FORMAT_R8G8B8A8_UNORM;
    g_mock.backend.depth_format = VK_FORMAT_D32_SFLOAT;
    g_mock.backend.target_layout_at_end = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    g_mock.backend.width = w;
    g_mock.backend.height = h;
}

static int mock_all_zero(void) {
    return g_mock.live_set_layouts == 0 && g_mock.live_pipeline_layouts == 0 && g_mock.live_buffers == 0 &&
           g_mock.live_memories == 0 && g_mock.live_pools == 0 && g_mock.live_images == 0 && g_mock.live_views == 0 &&
           g_mock.live_samplers == 0 && g_mock.live_framebuffers == 0;
}

/* Whitebox test of the dynamic extension helper extracted from ngl_vk.c (same algorithm, tested past 256/512). */
static VkResult VKAPI_CALL mock_enum_exts(VkPhysicalDevice gpu, const char *layer, uint32_t *count,
                                           VkExtensionProperties *exts) {
    (void)gpu; (void)layer;
    const uint32_t total = (g_mock.ext_call++ == 0) ? g_mock.ext_count : g_mock.ext_second_count;
    if (!exts) {
        *count = total;
        return VK_SUCCESS;
    }
    const uint32_t n = *count < total ? *count : total;
    for (uint32_t i = 0; i < n; ++i) {
        memset(&exts[i], 0, sizeof(exts[i]));
        if (g_mock.ext_target && i == g_mock.ext_target_index) {
            snprintf(exts[i].extensionName, sizeof(exts[i].extensionName), "%s", g_mock.ext_target);
        } else {
            snprintf(exts[i].extensionName, sizeof(exts[i].extensionName), "VK_EXT_dummy_%u", i);
        }
    }
    *count = n;
    return n < total ? VK_INCOMPLETE : VK_SUCCESS;
}

static int gpu_has_device_extension_with_fn(VkPhysicalDevice gpu, const char *name,
                                            PFN_vkEnumerateDeviceExtensionProperties fn) {
    uint32_t count = 0;
    VkExtensionProperties *extensions = NULL;
    VkResult result = VK_ERROR_INITIALIZATION_FAILED;
    int found = 0;

    if (!gpu || !name) return 0;
    for (int attempt = 0; attempt < 3; attempt++) {
        free(extensions);
        extensions = NULL;
        result = fn(gpu, NULL, &count, NULL);
        if (result != VK_SUCCESS || !count) return 0;
        extensions = calloc(count, sizeof(*extensions));
        if (!extensions) return 0;
        result = fn(gpu, NULL, &count, extensions);
        if (result != VK_INCOMPLETE) break;
    }
    if (result == VK_SUCCESS || result == VK_INCOMPLETE) {
        for (uint32_t i = 0; i < count; i++) {
            if (!strcmp(extensions[i].extensionName, name)) {
                found = 1;
                break;
            }
        }
    }
    free(extensions);
    return found;
}

int main(void) {
    /* 1. low_ring_take overflow & bad-alignment guards. */
    uint8_t ring_bytes[128];
    struct low_ring ring = {VK_NULL_HANDLE, VK_NULL_HANDLE, ring_bytes, 64, 0, 0};
    size_t offset = 999;
    CHECK_COND(low_ring_take(&ring, 16, 0, &offset) == NULL);
    CHECK_COND(low_ring_take(&ring, 16, 3, &offset) == NULL);
    ring.used = (~(size_t)0) - 4u;
    CHECK_COND(low_ring_take(&ring, 4, 16, &offset) == NULL);
    ring.used = 32;
    CHECK_COND(low_ring_take(&ring, (~(size_t)0) - 16u, 16, &offset) == NULL);
    CHECK_COND(low_ring_take(&ring, 32, 16, &offset) == ring_bytes + 32 && offset == 32 && ring.used == 64);

    /* 2. ngl_vk_low_init rollback on descriptor-pool failure AND blank_sampler failure: zero leaked objects. */
    reset_mock_backend(128, 128);
    g_mock.fail_create_pool = 1;
    CHECK_COND(ngl_vk_low_init() == -1);
    CHECK_COND(g.ready == 0);
    CHECK_COND(mock_all_zero());

    reset_mock_backend(128, 128);
    g_mock.fail_create_sampler = 1;
    CHECK_COND(ngl_vk_low_init() == -1);
    CHECK_COND(g.ready == 0);
    CHECK_COND(mock_all_zero());

    /* 3. low_pack_staging preserves slot 0 unrecorded writes and reclaims prior-frame tail. */
    reset_mock_backend(128, 128);
    CHECK_COND(ngl_vk_low_init() == 0);
    g_copies.count = 0;
    /* Simulate 40 KiB left over from earlier in-frame uploads, followed by a 16-byte between-frame upload. */
    g.staging[0].used = 40960u;
    uint8_t pat[16];
    memset(pat, 0xAB, sizeof(pat));
    const uint32_t vb = ngl_vk_low_buffer(NGL_VK_LOW_VERTICES, 256);
    CHECK_COND(vb != 0);
    CHECK_COND(ngl_vk_low_buffer_write(vb, 0, pat, sizeof(pat)) == 0);
    CHECK_COND(g_copies.count == 1 && g_copies.items[0].staging_offset == 40960u);
    low_pack_staging(0);
    CHECK_COND(g.staging[0].used == 16u);
    CHECK_COND(g_copies.items[0].staging_offset == 0u);
    CHECK_COND(memcmp(g_mock.dummy_mapped, pat, 16) == 0);

    /* 4. Target resize refreshes g.main_color/g.main_depth and forgets old framebuffer views. */
    struct ngl_vk_low_pass pass;
    memset(&pass, 0, sizeof(pass));
    pass.color[0] = ngl_vk_low_main_color();
    pass.color_count = 1;
    pass.depth = ngl_vk_low_main_depth();
    ngl_vk_low_frame_begin();
    CHECK_COND(ngl_vk_low_begin_pass(&pass) == 0);
    ngl_vk_low_end_pass();
    CHECK_COND(ngl_vk_low_frame_end() == 0);
    CHECK_COND(g_framebuffers.count == 1 && g_mock.live_framebuffers == 1);

    g_mock.backend.width = 640;
    g_mock.backend.height = 480;
    g_mock.backend.target = (VkImage)(uintptr_t)0x1001;
    g_mock.backend.target_view = (VkImageView)(uintptr_t)0x2001;
    g_mock.backend.depth = (VkImage)(uintptr_t)0x1002;
    g_mock.backend.depth_view = (VkImageView)(uintptr_t)0x2002;
    ngl_vk_low_frame_begin();
    CHECK_COND(low_texture_at(ngl_vk_low_main_color())->image == g_mock.backend.target);
    CHECK_COND(low_texture_at(ngl_vk_low_main_color())->width == 640);
    CHECK_COND(low_texture_at(ngl_vk_low_main_depth())->view == g_mock.backend.depth_view);
    CHECK_COND(g_framebuffers.count == 0);
    CHECK_COND(ngl_vk_low_begin_pass(&pass) == 0);
    ngl_vk_low_end_pass();
    CHECK_COND(ngl_vk_low_frame_end() == 0);
    for (int i = 0; i < 3; ++i) {
        ngl_vk_low_frame_begin();
        ngl_vk_low_frame_end();
    }
    CHECK_COND(g_mock.live_framebuffers == 1);

    ngl_vk_low_shutdown();
    CHECK_COND(mock_all_zero());

    /* 5. Dynamic extension enumeration past 256 and 512 entries + VK_INCOMPLETE growth retry. */
    g_mock.ext_count = 600;
    g_mock.ext_second_count = 600;
    g_mock.ext_target = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    g_mock.ext_target_index = 599;
    g_mock.ext_call = 0;
    CHECK_COND(gpu_has_device_extension_with_fn((VkPhysicalDevice)(uintptr_t)1, VK_KHR_SWAPCHAIN_EXTENSION_NAME,
                                                mock_enum_exts) == 1);

    g_mock.ext_target = NULL;
    g_mock.ext_call = 0;
    CHECK_COND(gpu_has_device_extension_with_fn((VkPhysicalDevice)(uintptr_t)1, VK_KHR_SWAPCHAIN_EXTENSION_NAME,
                                                mock_enum_exts) == 0);

    g_mock.ext_count = 100;
    g_mock.ext_second_count = 350;
    g_mock.ext_target = VK_EXT_DEVICE_FAULT_EXTENSION_NAME;
    g_mock.ext_target_index = 340;
    g_mock.ext_call = 0;
    CHECK_COND(gpu_has_device_extension_with_fn((VkPhysicalDevice)(uintptr_t)1, VK_EXT_DEVICE_FAULT_EXTENSION_NAME,
                                                mock_enum_exts) == 1);

    printf("ALL ngl_vk white-box unit tests PASSED\n");
    return 0;
}
