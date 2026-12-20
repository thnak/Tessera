#version 450
// SPDX-License-Identifier: MIT

// 3D viewer PBR-lite vertex stage (ADR-099 slice 4): the same 32B `viewer3d::Vertex` as the unlit
// program, plus the per-vertex material index (UInt at location 3 - same value for every vertex
// of a draw). Push constants carry only the composed view-projection and the draw's world matrix
// (128 bytes, the manifest limit).

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in uint in_material;

layout(push_constant) uniform PushConstants {
    mat4 view_projection;
    mat4 world;
} pc;

layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec3 out_normal;
layout(location = 2) out vec3 out_world_pos;
layout(location = 3) out flat uint out_material;

void main() {
    vec4 world_pos = pc.world * vec4(in_position, 1.0);
    gl_Position = pc.view_projection * world_pos;
    out_uv = in_uv;
    out_normal = mat3(pc.world) * in_normal;
    out_world_pos = world_pos.xyz;
    out_material = in_material;
}
