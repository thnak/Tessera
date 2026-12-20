#version 450
// SPDX-License-Identifier: MIT

// 3D viewer unlit vertex stage (ADR-099 slice 4): one 32B `viewer3d::Vertex` in (position Float3,
// normal Float3, UV Float2) plus a per-vertex material index (UInt, same index for every vertex
// of the draw - carried as an attribute so push constants stay within the 128-byte manifest
// limit). World position is computed for `gl_Position` only; the fragment needs UV + the record
// index.

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in uint in_material;

layout(push_constant) uniform PushConstants {
    mat4 view_projection;
    mat4 world;
} pc;

layout(location = 0) out vec2 out_uv;
layout(location = 1) out flat uint out_material;

void main() {
    gl_Position = pc.view_projection * pc.world * vec4(in_position, 1.0);
    out_uv = in_uv;
    out_material = in_material;
}
