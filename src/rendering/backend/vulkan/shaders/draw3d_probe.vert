#version 450
// SPDX-License-Identifier: MIT

// Draw-3D probe vertex stage (RHI 1.28, ADR-099 slice 3): a mesh vertex in, a per-vertex colour
// out. The colour interpolates across the triangle, so a golden can tell which triangle and which
// part of it covered a pixel - handy for proving depth order and culling without a lighting model.
//
// This is a test fixture, not a production shader: it exists so indexed draws, depth order and
// back-face culling are proven end to end on a real device by tests/gpu/vulkan/draw3d_vulkan_tests.

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec4 in_color;

layout(push_constant) uniform PushConstants {
    mat4 view_projection;
} pc;

layout(location = 0) out vec4 out_color;

void main() {
    gl_Position = pc.view_projection * vec4(in_position, 1.0);
    out_color = in_color;
}
