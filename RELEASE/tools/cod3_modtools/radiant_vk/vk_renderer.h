// Hardware Vulkan 3D Renderer (swapchain, depth buffer, push-constant camera MVP & dynamic geometry)
#pragma once

#include "scene_io.h"

#if COD3_HAS_SDL3_VULKAN
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <vector>

namespace cod3::radiant {

class VulkanViewportRenderer {
public:
    ~VulkanViewportRenderer() { Shutdown(); }

    bool Init(SDL_Window* window, const std::string& exe_dir) {
        window_ = window;
        Uint32 ext_count = 0;
        const char* const* exts = SDL_Vulkan_GetInstanceExtensions(&ext_count);
        VkApplicationInfo app_info{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app_info.pApplicationName = "CoD3 Radiant + Forge VK";
        app_info.apiVersion = VK_API_VERSION_1_2;

        VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ici.pApplicationInfo = &app_info;
        ici.enabledExtensionCount = ext_count;
        ici.ppEnabledExtensionNames = exts;

        if (vkCreateInstance(&ici, nullptr, &instance_) != VK_SUCCESS) return false;
        if (!SDL_Vulkan_CreateSurface(window_, instance_, nullptr, &surface_)) return false;
        if (!PickPhysicalDeviceAndQueue()) return false;
        if (!CreateLogicalDevice()) return false;
        if (!CreateSwapchainAndDepth()) return false;
        if (!CreateRenderPass()) return false;
        if (!CreateFramebuffers()) return false;
        if (!CreatePipeline(exe_dir)) return false;
        if (!CreateCommandAndSyncObjects()) return false;
        if (!EnsureVertexCapacity(65536)) return false;
        ready_ = true;
        return true;
    }

    bool DrawFrame(const Mat4& view_proj, const std::vector<VertexPC>& verts) {
        if (!ready_) return false;
        vkWaitForFences(device_, 1, &in_flight_, VK_TRUE, UINT64_MAX);
        uint32_t img_idx = 0;
        const VkResult acq = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, img_avail_, VK_NULL_HANDLE, &img_idx);
        if (acq == VK_ERROR_OUT_OF_DATE_KHR) {
            RecreateSwapchain();
            return true;
        }
        if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) return false;

        vkResetFences(device_, 1, &in_flight_);
        if (!EnsureVertexCapacity(std::max<size_t>(verts.size(), 6))) return false;
        if (!verts.empty()) {
            void* mapped = nullptr;
            vkMapMemory(device_, vb_mem_, 0, verts.size() * sizeof(VertexPC), 0, &mapped);
            std::memcpy(mapped, verts.data(), verts.size() * sizeof(VertexPC));
            vkUnmapMemory(device_, vb_mem_);
        }

        vkResetCommandBuffer(cmd_, 0);
        VkCommandBufferBeginInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        vkBeginCommandBuffer(cmd_, &cbi);

        VkClearValue clears[2]{};
        clears[0].color = {{0.078f, 0.094f, 0.118f, 1.0f}};
        clears[1].depthStencil = {1.0f, 0};

        VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rbi.renderPass = render_pass_;
        rbi.framebuffer = framebuffers_[img_idx];
        rbi.renderArea = {{0, 0}, extent_};
        rbi.clearValueCount = 2;
        rbi.pClearValues = clears;

        vkCmdBeginRenderPass(cmd_, &rbi, VK_SUBPASS_CONTENTS_INLINE);
        if (pipeline_ != VK_NULL_HANDLE && !verts.empty()) {
            vkCmdBindPipeline(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
            VkViewport vp{0.0f, 0.0f, static_cast<float>(extent_.width), static_cast<float>(extent_.height), 0.0f, 1.0f};
            VkRect2D sc{{0, 0}, extent_};
            vkCmdSetViewport(cmd_, 0, 1, &vp);
            vkCmdSetScissor(cmd_, 0, 1, &sc);
            vkCmdPushConstants(cmd_, pipe_layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), view_proj.m.data());
            VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd_, 0, 1, &vb_, &offset);
            vkCmdDraw(cmd_, static_cast<uint32_t>(verts.size()), 1, 0, 0);
        }
        vkCmdEndRenderPass(cmd_);
        vkEndCommandBuffer(cmd_);

        VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.waitSemaphoreCount = 1;
        si.pWaitSemaphores = &img_avail_;
        si.pWaitDstStageMask = &wait_stage;
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd_;
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &render_done_;
        vkQueueSubmit(queue_, 1, &si, in_flight_);

        VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &render_done_;
        pi.swapchainCount = 1;
        pi.pSwapchains = &swapchain_;
        pi.pImageIndices = &img_idx;
        const VkResult pres = vkQueuePresentKHR(queue_, &pi);
        if (pres == VK_ERROR_OUT_OF_DATE_KHR || pres == VK_SUBOPTIMAL_KHR) RecreateSwapchain();
        return true;
    }

    float Aspect() const {
        return extent_.height ? static_cast<float>(extent_.width) / static_cast<float>(extent_.height) : 1.5f;
    }

    void Shutdown() {
        if (device_ != VK_NULL_HANDLE) vkDeviceWaitIdle(device_);
        CleanupSwapchain();
        if (vb_) vkDestroyBuffer(device_, vb_, nullptr);
        if (vb_mem_) vkFreeMemory(device_, vb_mem_, nullptr);
        if (pipeline_) vkDestroyPipeline(device_, pipeline_, nullptr);
        if (pipe_layout_) vkDestroyPipelineLayout(device_, pipe_layout_, nullptr);
        if (render_pass_) vkDestroyRenderPass(device_, render_pass_, nullptr);
        if (img_avail_) vkDestroySemaphore(device_, img_avail_, nullptr);
        if (render_done_) vkDestroySemaphore(device_, render_done_, nullptr);
        if (in_flight_) vkDestroyFence(device_, in_flight_, nullptr);
        if (cmd_pool_) vkDestroyCommandPool(device_, cmd_pool_, nullptr);
        if (device_) vkDestroyDevice(device_, nullptr);
        if (surface_) SDL_Vulkan_DestroySurface(instance_, surface_, nullptr);
        if (instance_) vkDestroyInstance(instance_, nullptr);
        device_ = VK_NULL_HANDLE;
        surface_ = VK_NULL_HANDLE;
        instance_ = VK_NULL_HANDLE;
        ready_ = false;
    }

private:
    bool PickPhysicalDeviceAndQueue() {
        uint32_t cnt = 0;
        vkEnumeratePhysicalDevices(instance_, &cnt, nullptr);
        if (cnt == 0) return false;
        std::vector<VkPhysicalDevice> devs(cnt);
        vkEnumeratePhysicalDevices(instance_, &cnt, devs.data());
        for (auto d : devs) {
            uint32_t qcnt = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(d, &qcnt, nullptr);
            std::vector<VkQueueFamilyProperties> qf(qcnt);
            vkGetPhysicalDeviceQueueFamilyProperties(d, &qcnt, qf.data());
            for (uint32_t i = 0; i < qcnt; ++i) {
                VkBool32 present = VK_FALSE;
                vkGetPhysicalDeviceSurfaceSupportKHR(d, i, surface_, &present);
                if ((qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) {
                    phys_ = d;
                    queue_family_ = i;
                    return true;
                }
            }
        }
        return false;
    }

    bool CreateLogicalDevice() {
        float prio = 1.0f;
        VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        qci.queueFamilyIndex = queue_family_;
        qci.queueCount = 1;
        qci.pQueuePriorities = &prio;
        const char* dev_exts[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        dci.queueCreateInfoCount = 1;
        dci.pQueueCreateInfos = &qci;
        dci.enabledExtensionCount = 1;
        dci.ppEnabledExtensionNames = dev_exts;
        if (vkCreateDevice(phys_, &dci, nullptr, &device_) != VK_SUCCESS) return false;
        vkGetDeviceQueue(device_, queue_family_, 0, &queue_);
        return true;
    }

    uint32_t FindMemType(uint32_t filter, VkMemoryPropertyFlags props) {
        VkPhysicalDeviceMemoryProperties mp{};
        vkGetPhysicalDeviceMemoryProperties(phys_, &mp);
        for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
            if ((filter & (1u << i)) && (mp.memoryTypes[i].propertyFlags & props) == props) return i;
        }
        return 0;
    }

    bool CreateSwapchainAndDepth() {
        VkSurfaceCapabilitiesKHR caps{};
        vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys_, surface_, &caps);
        int w = 1120, h = 720;
        SDL_GetWindowSizeInPixels(window_, &w, &h);
        extent_ = caps.currentExtent;
        if (extent_.width == UINT32_MAX) {
            extent_.width = std::clamp(static_cast<uint32_t>(w), caps.minImageExtent.width, caps.maxImageExtent.width);
            extent_.height = std::clamp(static_cast<uint32_t>(h), caps.minImageExtent.height, caps.maxImageExtent.height);
        }
        uint32_t fcnt = 0;
        vkGetPhysicalDeviceSurfaceFormatsKHR(phys_, surface_, &fcnt, nullptr);
        std::vector<VkSurfaceFormatKHR> fmts(fcnt);
        vkGetPhysicalDeviceSurfaceFormatsKHR(phys_, surface_, &fcnt, fmts.data());
        color_fmt_ = fmts.empty() ? VK_FORMAT_B8G8R8A8_UNORM : fmts[0].format;
        VkColorSpaceKHR cs = fmts.empty() ? VK_COLOR_SPACE_SRGB_NONLINEAR_KHR : fmts[0].colorSpace;

        VkSwapchainCreateInfoKHR sci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        sci.surface = surface_;
        sci.minImageCount = std::max(2u, caps.minImageCount);
        sci.imageFormat = color_fmt_;
        sci.imageColorSpace = cs;
        sci.imageExtent = extent_;
        sci.imageArrayLayers = 1;
        sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        sci.preTransform = caps.currentTransform;
        sci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        sci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
        sci.clipped = VK_TRUE;
        if (vkCreateSwapchainKHR(device_, &sci, nullptr, &swapchain_) != VK_SUCCESS) return false;

        uint32_t icnt = 0;
        vkGetSwapchainImagesKHR(device_, swapchain_, &icnt, nullptr);
        std::vector<VkImage> imgs(icnt);
        vkGetSwapchainImagesKHR(device_, swapchain_, &icnt, imgs.data());
        color_views_.resize(icnt);
        for (uint32_t i = 0; i < icnt; ++i) {
            VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vci.image = imgs[i];
            vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vci.format = color_fmt_;
            vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCreateImageView(device_, &vci, nullptr, &color_views_[i]);
        }

        // Depth image
        VkImageCreateInfo dici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        dici.imageType = VK_IMAGE_TYPE_2D;
        dici.format = VK_FORMAT_D32_SFLOAT;
        dici.extent = {extent_.width, extent_.height, 1};
        dici.mipLevels = 1;
        dici.arrayLayers = 1;
        dici.samples = VK_SAMPLE_COUNT_1_BIT;
        dici.tiling = VK_IMAGE_TILING_OPTIMAL;
        dici.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        vkCreateImage(device_, &dici, nullptr, &depth_img_);
        VkMemoryRequirements mr{};
        vkGetImageMemoryRequirements(device_, depth_img_, &mr);
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = mr.size;
        mai.memoryTypeIndex = FindMemType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        vkAllocateMemory(device_, &mai, nullptr, &depth_mem_);
        vkBindImageMemory(device_, depth_img_, depth_mem_, 0);
        VkImageViewCreateInfo dvci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        dvci.image = depth_img_;
        dvci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        dvci.format = VK_FORMAT_D32_SFLOAT;
        dvci.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        vkCreateImageView(device_, &dvci, nullptr, &depth_view_);
        return true;
    }

    bool CreateRenderPass() {
        VkAttachmentDescription atts[2]{};
        atts[0].format = color_fmt_;
        atts[0].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        atts[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        atts[1].format = VK_FORMAT_D32_SFLOAT;
        atts[1].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        VkAttachmentReference cref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference dref{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments = &cref;
        sub.pDepthStencilAttachment = &dref;

        VkRenderPassCreateInfo rpci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rpci.attachmentCount = 2;
        rpci.pAttachments = atts;
        rpci.subpassCount = 1;
        rpci.pSubpasses = &sub;
        return vkCreateRenderPass(device_, &rpci, nullptr, &render_pass_) == VK_SUCCESS;
    }

    bool CreateFramebuffers() {
        framebuffers_.resize(color_views_.size());
        for (size_t i = 0; i < color_views_.size(); ++i) {
            VkImageView views[2] = {color_views_[i], depth_view_};
            VkFramebufferCreateInfo fci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            fci.renderPass = render_pass_;
            fci.attachmentCount = 2;
            fci.pAttachments = views;
            fci.width = extent_.width;
            fci.height = extent_.height;
            fci.layers = 1;
            if (vkCreateFramebuffer(device_, &fci, nullptr, &framebuffers_[i]) != VK_SUCCESS) return false;
        }
        return true;
    }

    static std::vector<char> ReadSpv(const std::filesystem::path& p) {
        std::ifstream ifs(p, std::ios::binary | std::ios::ate);
        if (!ifs.is_open()) return {};
        const size_t sz = static_cast<size_t>(ifs.tellg());
        std::vector<char> buf(sz);
        ifs.seekg(0);
        ifs.read(buf.data(), static_cast<std::streamsize>(sz));
        return buf;
    }

    bool CreatePipeline(const std::string& exe_dir) {
        VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4)};
        VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &pcr;
        if (vkCreatePipelineLayout(device_, &plci, nullptr, &pipe_layout_) != VK_SUCCESS) return false;

        const auto vs_bytes = ReadSpv(std::filesystem::path(exe_dir) / "viewport.vert.spv");
        const auto fs_bytes = ReadSpv(std::filesystem::path(exe_dir) / "viewport.frag.spv");
        if (vs_bytes.empty() || fs_bytes.empty()) {
            std::cerr << "radiant_vk: SPIR-V shaders not beside binary; rendering background clear only\n";
            return true;
        }
        auto make_mod = [&](const std::vector<char>& code) {
            VkShaderModuleCreateInfo smci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            smci.codeSize = code.size();
            smci.pCode = reinterpret_cast<const uint32_t*>(code.data());
            VkShaderModule m = VK_NULL_HANDLE;
            vkCreateShaderModule(device_, &smci, nullptr, &m);
            return m;
        };
        VkShaderModule vm = make_mod(vs_bytes), fm = make_mod(fs_bytes);
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vm;
        stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fm;
        stages[1].pName = "main";

        VkVertexInputBindingDescription bind{0, sizeof(VertexPC), VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription attrs[2]{
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
        };
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &bind;
        vi.vertexAttributeDescriptionCount = 2;
        vi.pVertexAttributeDescriptions = attrs;

        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = 1;
        vp.scissorCount = 1;

        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = VK_TRUE;
        ds.depthWriteEnable = VK_TRUE;
        ds.depthCompareOp = VK_COMPARE_OP_LESS;

        VkPipelineColorBlendAttachmentState cba{};
        cba.colorWriteMask = 0xF;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1;
        cb.pAttachments = &cba;

        VkDynamicState dyn_states[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dyn.dynamicStateCount = 2;
        dyn.pDynamicStates = dyn_states;

        VkGraphicsPipelineCreateInfo gpci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        gpci.stageCount = 2;
        gpci.pStages = stages;
        gpci.pVertexInputState = &vi;
        gpci.pInputAssemblyState = &ia;
        gpci.pViewportState = &vp;
        gpci.pRasterizationState = &rs;
        gpci.pMultisampleState = &ms;
        gpci.pDepthStencilState = &ds;
        gpci.pColorBlendState = &cb;
        gpci.pDynamicState = &dyn;
        gpci.layout = pipe_layout_;
        gpci.renderPass = render_pass_;
        const VkResult r = vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &gpci, nullptr, &pipeline_);
        vkDestroyShaderModule(device_, vm, nullptr);
        vkDestroyShaderModule(device_, fm, nullptr);
        return r == VK_SUCCESS;
    }

    bool CreateCommandAndSyncObjects() {
        VkCommandPoolCreateInfo cpci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        cpci.queueFamilyIndex = queue_family_;
        if (vkCreateCommandPool(device_, &cpci, nullptr, &cmd_pool_) != VK_SUCCESS) return false;
        VkCommandBufferAllocateInfo cbai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cbai.commandPool = cmd_pool_;
        cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cbai.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(device_, &cbai, &cmd_) != VK_SUCCESS) return false;
        VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        vkCreateSemaphore(device_, &sci, nullptr, &img_avail_);
        vkCreateSemaphore(device_, &sci, nullptr, &render_done_);
        vkCreateFence(device_, &fci, nullptr, &in_flight_);
        return true;
    }

    bool EnsureVertexCapacity(size_t vert_count) {
        const size_t need = vert_count * sizeof(VertexPC);
        if (need <= vb_capacity_ && vb_ != VK_NULL_HANDLE) return true;
        vkDeviceWaitIdle(device_);
        if (vb_) vkDestroyBuffer(device_, vb_, nullptr);
        if (vb_mem_) vkFreeMemory(device_, vb_mem_, nullptr);
        vb_capacity_ = std::max(need, size_t(128 * 1024));

        VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bci.size = vb_capacity_;
        bci.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
        if (vkCreateBuffer(device_, &bci, nullptr, &vb_) != VK_SUCCESS) return false;
        VkMemoryRequirements mr{};
        vkGetBufferMemoryRequirements(device_, vb_, &mr);
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = mr.size;
        mai.memoryTypeIndex = FindMemType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (vkAllocateMemory(device_, &mai, nullptr, &vb_mem_) != VK_SUCCESS) return false;
        vkBindBufferMemory(device_, vb_, vb_mem_, 0);
        return true;
    }

    void RecreateSwapchain() {
        vkDeviceWaitIdle(device_);
        CleanupSwapchain();
        CreateSwapchainAndDepth();
        CreateFramebuffers();
    }

    void CleanupSwapchain() {
        for (auto fb : framebuffers_) vkDestroyFramebuffer(device_, fb, nullptr);
        framebuffers_.clear();
        for (auto v : color_views_) vkDestroyImageView(device_, v, nullptr);
        color_views_.clear();
        if (depth_view_) vkDestroyImageView(device_, depth_view_, nullptr);
        if (depth_img_) vkDestroyImage(device_, depth_img_, nullptr);
        if (depth_mem_) vkFreeMemory(device_, depth_mem_, nullptr);
        if (swapchain_) vkDestroySwapchainKHR(device_, swapchain_, nullptr);
        depth_view_ = VK_NULL_HANDLE; depth_img_ = VK_NULL_HANDLE; depth_mem_ = VK_NULL_HANDLE; swapchain_ = VK_NULL_HANDLE;
    }

    SDL_Window* window_ = nullptr;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice phys_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    uint32_t queue_family_ = 0;
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat color_fmt_ = VK_FORMAT_B8G8R8A8_UNORM;
    VkExtent2D extent_{1120, 720};
    std::vector<VkImageView> color_views_;
    VkImage depth_img_ = VK_NULL_HANDLE;
    VkDeviceMemory depth_mem_ = VK_NULL_HANDLE;
    VkImageView depth_view_ = VK_NULL_HANDLE;
    VkRenderPass render_pass_ = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> framebuffers_;
    VkPipelineLayout pipe_layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    VkCommandPool cmd_pool_ = VK_NULL_HANDLE;
    VkCommandBuffer cmd_ = VK_NULL_HANDLE;
    VkSemaphore img_avail_ = VK_NULL_HANDLE, render_done_ = VK_NULL_HANDLE;
    VkFence in_flight_ = VK_NULL_HANDLE;
    VkBuffer vb_ = VK_NULL_HANDLE;
    VkDeviceMemory vb_mem_ = VK_NULL_HANDLE;
    size_t vb_capacity_ = 0;
    bool ready_ = false;
};

}  // namespace cod3::radiant
#endif
