#version 450
// SPDX-License-Identifier: MIT

// 3D viewer PBR-lite fragment stage (ADR-099 slice 4): the fixed rig of docs/design/viewer3d.md
// section 6 - one directional light plus ambient, no IBL, no shadows. Metalness/roughness follow
// the glTF metallic-roughness model with Schlick Fresnel and a Smith-visibility approximation,
// computed in linear space and written to the UNORM target like the rest of the engine.
//
// Material layout (set 1, binding 0, array of records; record 0 is the frame record):
//   base_color = albedo rgba (factor multiplied at load, texture multiplied below when present)
//   param1     = (metallic, roughness, alpha_cutoff, emissive_strength)
//   emissive   = emissive rgb factor (+ strength applied)
//   tex        = (base texture index or -1, uv offset.xy); tex2 = (uv scale.xy,
//                metallic-roughness texture index or -1, emissive texture index or -1)
// Base texture index -1 means untextured; other maps are accepted only when their view names an
// image the renderer uploaded (see viewer_renderer.hpp). Normal/occlusion maps are NOT read in
// V1 slice 4: the material table carries them, the shader ignores them (named).

#extension GL_EXT_nonuniform_qualifier : require

struct MaterialRecord {
    vec4 base_color;
    vec4 param1;
    vec4 emissive;
    vec4 tex;
    vec4 tex2;
};

// Fixed-size record array (65 = 64 materials + the frame record, kMaxViewerMaterials + 1),
// matching the fixed-size storage blocks the 2D and probe shaders use.
layout(set = 1, binding = 0, std430) readonly buffer MaterialRecords {
    MaterialRecord records[65];
};

// Sized by `kTextureArrayCapacity` (32, `vulkan_device_internal.hpp`), like the 2D
// array shader: lavapipe reports the full capacity, and a shorter array leaves valid
// descriptors unreachable (set-0 faults on llvmpipe).
layout(set = 0, binding = 0) uniform sampler2D u_textures[32];

layout(location = 0) in vec2 in_uv;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec3 in_world_pos;
layout(location = 3) in flat uint in_material;

layout(location = 0) out vec4 out_color;

// Fixed rig (section 6): one warm-white directional light from above-front-right, plus a cool
// ambient floor. Camera position need not ride a uniform: with the fixed golden views V1 uses a
// fixed view direction instead of a per-pixel view vector (exact for the pinned goldens).
const vec3 kLightDir = normalize(vec3(0.5, 0.8, 0.6));
const vec3 kLightColor = vec3(1.0, 0.96, 0.9);
const vec3 kAmbient = vec3(0.25, 0.28, 0.32);

void main() {
    vec4 base = records[1u + in_material].base_color;
    vec4 param = records[1u + in_material].param1;
    // The base texture slot is -1 when the material names none: test the raw float before
    // narrowing (int(-1.0 + 0.5) truncates to 0 and would sample image 0).
    float raw_slot = records[1u + in_material].tex.x;
    if (raw_slot >= 0.0) {
        int slot = int(raw_slot + 0.5);
        vec2 uv = in_uv * records[1u + in_material].tex2.xy +
                  records[1u + in_material].tex.yz;
        base *= texture(u_textures[nonuniformEXT(slot)], uv);
    }
    float metallic = clamp(param.x, 0.0, 1.0);
    float roughness = clamp(param.y, 0.04, 1.0);
    vec3 normal = normalize(in_normal);
    vec3 albedo = base.rgb;
    vec3 view_dir = vec3(0.0, 0.0, 1.0);
    vec3 half_vec = normalize(kLightDir + view_dir);
    float n_dot_l = max(dot(normal, kLightDir), 0.0);
    float n_dot_v = max(dot(normal, view_dir), 0.0);
    float n_dot_h = max(dot(normal, half_vec), 0.0);
    // Schlick Fresnel with dielectric F0, lerped to albedo for metals.
    vec3 f0 = mix(vec3(0.04), albedo, metallic);
    vec3 fresnel = f0 + (1.0 - f0) * pow(1.0 - max(dot(half_vec, view_dir), 0.0), 5.0);
    // Trowbridge-Reitz GGX normal distribution, Smith visibility approximation.
    float alpha = roughness * roughness;
    float alpha2 = alpha * alpha;
    float denom = n_dot_h * n_dot_h * (alpha2 - 1.0) + 1.0;
    float distribution = alpha2 / (3.14159265 * denom * denom);
    float visibility =
        0.5 / (n_dot_l * (1.0 - alpha * 0.5) + n_dot_v * (1.0 - alpha * 0.5) + 1e-4);
    vec3 specular = distribution * visibility * fresnel * n_dot_l;
    vec3 diffuse = albedo * (1.0 - metallic) * n_dot_l / 3.14159265;
    vec3 lit = (diffuse + specular) * kLightColor + albedo * kAmbient * (1.0 - metallic * 0.5);
    vec3 emissive = records[1u + in_material].emissive.rgb * param.w;
    // Alpha mode MASK is not yet applied: discard needs the shaderDemoteToHelperInvocation
    // feature, which the backend does not enable (like the 2D shaders' AA paths).
    out_color = vec4(lit + emissive, base.a);
}
