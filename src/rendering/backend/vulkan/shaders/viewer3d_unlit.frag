#version 450
// SPDX-License-Identifier: MIT

// 3D viewer unlit fragment stage (ADR-099 slice 4): albedo = base-color factor, optionally
// textured, gamma is the 2D pipeline's (linear values written to an UNORM target, like the probe).
// The material record layout (set 1, binding 0) is shared with the PBR program: base color first,
// so this stage reads only what it needs. Dynamic image indexing uses `nonuniformEXT`, the same
// qualifier the batched 2D shader uses for its texture array (backend declares the descriptor-
// indexing feature the same way).

#extension GL_EXT_nonuniform_qualifier : require

struct MaterialRecord {
    vec4 base_color; // record 0 is the frame record, not a material (see viewer_renderer.hpp)
    vec4 param1;     // metallic, roughness, alpha_cutoff, emissive_strength
    vec4 emissive;   // emissive rgb, unused slot
    vec4 tex;        // base texture index (or -1), uv offset.xy
    vec4 tex2;       // uv scale.xy, mr index, emissive index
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
layout(location = 1) in flat uint in_material;

layout(location = 0) out vec4 out_color;

void main() {
    // Draw d of material m reads record (1 + m).
    vec4 base = records[1u + in_material].base_color;
    // The base texture slot is -1 when the material names none: test the raw float before
    // narrowing (int(-1.0 + 0.5) truncates to 0 and would sample image 0).
    float raw_slot = records[1u + in_material].tex.x;
    if (raw_slot >= 0.0) {
        int slot = int(raw_slot + 0.5);
        vec2 uv = in_uv * records[1u + in_material].tex2.xy +
                  records[1u + in_material].tex.yz;
        base *= texture(u_textures[nonuniformEXT(slot)], uv);
    }
    // Alpha mode MASK is not yet applied: discard needs the shaderDemoteToHelperInvocation
    // feature, which the backend does not enable (like the 2D shaders' AA paths).
    out_color = base;
}
