// Pipelines for the passes that work on a whole picture: one triangle over the viewport (shaders/quad.vert), and a
// fragment shader that reads its pictures through descriptor sets.
#pragma once

#include "../device/gpu_device.h"
#include "../device/pipeline_cache_file.h"
#include "../scene/depth_direction.h"
#include "../shader_code.h"
#include "../vulkan_types.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class FullscreenPipelines {
public:
    // How what the shader writes goes into the picture drawn into. Those that blend keep that picture's own alpha.
    enum class Blend {
        none,               // it replaces what is there
        by_alpha,           // over what is there, by the alpha the shader writes
        premultiplied,      // the same for a color that is already times its alpha: the effect layer's blend back
        add,                // added to what is there: the sky glow
        depth_only,         // no color, but the depth the shader writes, whatever is there: the effect layer's fill
    };

    constexpr FullscreenPipelines(GpuDevice &gpu, PipelineCacheFile &pipeline_cache, DepthDirection &depth_direction)
        : gpu_(gpu), pipeline_cache_(pipeline_cache), depth_direction_(depth_direction) {}

    // 0, or -1 (said on stderr). The viewport and the scissor are set when it is drawn with.
    int make(const ShaderCode &fragment_shader, VkPipelineLayout layout, VkRenderPass render_pass, Blend blend,
             VkPipeline *pipeline) const;

private:
    GpuDevice &gpu_;
    PipelineCacheFile &pipeline_cache_;
    DepthDirection &depth_direction_;
};

}  // namespace
