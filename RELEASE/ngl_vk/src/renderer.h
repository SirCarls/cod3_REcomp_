// The renderer: the one object that owns every part of it.
//
// The parts are being turned into classes one by one (docs/MODULE-MAP.md). A part that is a class is a member
// here; the parts that are not yet are still the functions and the `vk` block in src/parts/.
#pragma once

#include "device/frame_commands.h"
#include "device/gpu_device.h"
#include "device/last_frame.h"
#include "device/pipeline_cache_file.h"
#include "device/startup_log.h"
#include "meshes/frame_corners.h"
#include "meshes/geometry_buffers.h"
#include "meshes/mesh_store.h"
#include "post/fullscreen_pipelines.h"
#include "post/shown_picture.h"
#include "probes/depth_probe.h"
#include "probes/device_loss_probe.h"
#include "probes/grass_twin.h"
#include "probes/pixel_probe.h"
#include "quads/game_picture.h"
#include "quads/quad_batch.h"
#include "scene/camo_paint.h"
#include "scene/depth_direction.h"
#include "scene/lamp_lights.h"
#include "scene/material_kinds.h"
#include "scene/cut_outs.h"
#include "scene/sea_water.h"
#include "textures/anisotropy.h"
#include "textures/draw_addressing.h"
#include "textures/draw_filters.h"
#include "textures/draw_sampling.h"
#include "textures/picture_sets.h"
#include "textures/samplers.h"
#include "textures/solid_picture.h"
#include "textures/texture_store.h"
#include "textures/texture_uploads.h"
#include "window/color_table_pass.h"
#include "window/picture_output.h"
#include "window/swapchain.h"
#include "window/window_color_table.h"
#include "window/window_copy.h"
#include "window/window_fit.h"
#include "window/window_overlay.h"
#include "window/window_readback.h"
#include "window/window_sharpening.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class Renderer {
public:
    StartupLog startup_log;
    DeviceLossProbe device_loss_probe;
    GpuDevice gpu{ device_loss_probe };
    FrameCommands commands{ gpu };
    PipelineCacheFile pipeline_cache;
    DepthDirection depth_direction;
    FullscreenPipelines fullscreen_pipelines{ gpu, pipeline_cache, depth_direction };
    DepthProbe depth_probe{ gpu, commands };
    PixelProbe pixel_probe{ gpu, commands };
    GrassTwin grass_twin{ gpu, pipeline_cache, device_loss_probe };
    LastFrame last_frame{ commands, depth_probe, pixel_probe };

    // The textures, and how draws read them
    PictureSetLayout picture_set_layout{ gpu };
    PictureSets picture_sets{ gpu, picture_set_layout };
    Samplers samplers{ gpu };
    TextureUploads texture_uploads{ gpu, commands, last_frame };
    TextureStore textures{ gpu, commands, last_frame, picture_sets, samplers, texture_uploads };
    SolidPicture empty_cube{ gpu, commands };       // black: for draws without a cube of their own
    DrawFilters draw_filters{ gpu, picture_set_layout, samplers, textures };
    DrawAddressing draw_addressing{ gpu, picture_set_layout, samplers, textures };
    DrawSampling draw_sampling{ gpu, commands, picture_set_layout, textures, draw_addressing };
    Anisotropy anisotropy{ gpu, commands, samplers, textures, draw_addressing };

    // The meshes
    GeometryBuffers geometry{ gpu, commands, last_frame };
    MeshStore meshes{ gpu, commands, geometry };
    FrameCorners frame_corners{ geometry };
    MaterialKinds material_kinds{ textures };
    CamoPaint camo_paint{ gpu, commands, pipeline_cache, samplers, textures };

    LampLights lamp_lights{ gpu };

    // What is drawn between the opaque meshes and the blended ones
    CutOuts cut_outs{ gpu, commands, pipeline_cache, depth_direction, picture_set_layout, geometry, meshes };
    SeaWater sea_water{ gpu,      commands,      last_frame, pipeline_cache, depth_direction, picture_set_layout,
                        samplers, draw_sampling, geometry,   meshes,         cut_outs };

    // What is drawn flat on the screen
    QuadBatch quads{ gpu, commands, pipeline_cache, picture_set_layout };
    GamePicture game_picture{ gpu, commands, picture_set_layout, picture_sets, samplers, fullscreen_pipelines };

    // The picture the scene goes into and the quads are drawn over, when the scene is drawn at another size
    ShownPicture shown_picture{ gpu, commands, picture_set_layout, picture_sets, samplers, fullscreen_pipelines };

    // The window, or the image of a program that shows the frames itself
    WindowFit window_fit;
    WindowOverlay window_overlay{ gpu, commands };
    WindowReadback window_readback{ gpu, commands, last_frame };
    Swapchain swapchain{ gpu, startup_log, window_overlay, window_readback };
    ColorTablePass color_table_pass{ gpu, picture_set_layout, picture_sets, samplers, fullscreen_pipelines };
    WindowColorTable window_color_table{ gpu, commands, color_table_pass };
    WindowSharpening window_sharpening{ gpu,          commands, picture_set_layout,
                                        picture_sets, samplers, fullscreen_pipelines };
    WindowCopy window_copy{ commands,          window_fit,     window_color_table,
                            window_sharpening, window_overlay, window_readback };
    PictureOutput picture_output{ gpu, commands, window_fit, color_table_pass };
};

}  // namespace
