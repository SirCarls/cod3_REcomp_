// A corner of a closed shape that keeps something out of itself (ngl_vk/cut_outs.h).
#version 450

// Direct3D's row-vector matrices, read here as their transposes, so matrix * vector is Direct3D's vector * matrix.
layout(push_constant) uniform Shape {
    mat4 world;
    mat4 view_projection;
} shape;

layout(location = 0) in vec3 position;

void main()
{
    vec3 place = (shape.world * vec4(position, 1.0)).xyz;

    gl_Position = shape.view_projection * vec4(place, 1.0);
    gl_Position.y = -gl_Position.y;             // Direct3D's clip space has y up, Vulkan's down
}
