// A face of a closed shape (ngl_vk/cut_outs.h). Where the opaque scene hides it, it turns the pixel's mark over: it
// writes 1, and the blending makes that 1 - the mark (CutOuts::make_pipeline). The console does the same with a depth
// test of "nearer or level" whose failure inverts the stencil.
#version 450

layout(constant_id = 1) const int REVERSED_DEPTH = 0;           // 1: the depth is 1 near and 0 far (DepthDirection)

layout(set = 0, binding = 0) uniform sampler2D scene_depth;     // the opaque scene's

layout(location = 0) out float turns_over;

void main()
{
    float scene = texelFetch(scene_depth, ivec2(gl_FragCoord.xy), 0).x;
    bool is_hidden = REVERSED_DEPTH != 0 ? gl_FragCoord.z < scene : gl_FragCoord.z > scene;

    if (!is_hidden)
        discard;
    turns_over = 1.0;
}
