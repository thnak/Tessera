// SPDX-License-Identifier: MIT
//
// The element manifest's `rhi::PipelineDesc` (issue #1137, docs/specs/custom-elements-v1.md
// sections 3 and 6): the resolved add-on shader and the element's pipeline state expressed through
// the RHI's own descriptor, so an element creates its pipeline with `Device::create_pipeline` like
// every other renderer. Split from `manifest.cpp` at the source-size limit.

#include "tessera/element/manifest.hpp"

#include <cstdint>
#include <string_view>

namespace tessera::element {
namespace {

// The `elements.json` pipeline vocabulary (the guide's example spells
// `triangle_list`/`less`/`back`/`opaque`). Unknown spellings fall back to the RHI defaults rather
// than refusing at draw time; `validate_manifest` does not restrict them today.
rendering::rhi::BlendMode blend_mode_from(std::string_view name) {
    if (name == "opaque" || name == "none") {
        return rendering::rhi::BlendMode::None;
    }
    if (name == "dual_source" || name == "dual-source") {
        return rendering::rhi::BlendMode::DualSource;
    }
    if (name == "destination_in" || name == "destination-in") {
        return rendering::rhi::BlendMode::DestinationIn;
    }
    if (name == "source_out" || name == "source-out") {
        return rendering::rhi::BlendMode::SourceOut;
    }
    if (name == "xor") {
        return rendering::rhi::BlendMode::Xor;
    }
    return rendering::rhi::BlendMode::Alpha;
}

rendering::rhi::CompareOp compare_op_from(std::string_view name) {
    if (name == "less_equal" || name == "less-equal" || name == "lessEqual") {
        return rendering::rhi::CompareOp::LessEqual;
    }
    if (name == "greater") {
        return rendering::rhi::CompareOp::Greater;
    }
    if (name == "greater_equal" || name == "greater-equal" || name == "greaterEqual") {
        return rendering::rhi::CompareOp::GreaterEqual;
    }
    if (name == "always") {
        return rendering::rhi::CompareOp::Always;
    }
    return rendering::rhi::CompareOp::Less;
}

rendering::rhi::CullMode cull_mode_from(std::string_view name) {
    if (name == "back") {
        return rendering::rhi::CullMode::Back;
    }
    if (name == "front") {
        return rendering::rhi::CullMode::Front;
    }
    return rendering::rhi::CullMode::None;
}

} // namespace

rendering::rhi::PipelineDesc pipeline_desc(const ElementManifest& manifest) {
    rendering::rhi::PipelineDesc desc;
    const ElementShaderPipeline& shader = manifest.shader_pipeline;
    desc.shader_id = shader.shader_id;
    desc.vertex_spirv = shader.vertex_spirv;
    desc.vertex_spirv_size = shader.vertex_spirv_bytes;
    desc.fragment_spirv = shader.fragment_spirv;
    desc.fragment_spirv_size = shader.fragment_spirv_bytes;
    desc.vertex_layout.stride = shader.vertex_stride;
    desc.vertex_layout.attributes = shader.vertex_attributes.data();
    desc.vertex_layout.attribute_count =
        static_cast<std::uint32_t>(shader.vertex_attributes.size());
    desc.push_constant_size = shader.push_constant_size;
    // `validate_manifest` only accepts `rgba8_unorm` today (spec section 3); the descriptor
    // follows that one value rather than inventing a second format table.
    desc.color_format = rendering::rhi::TextureFormat::R8G8B8A8Unorm;
    desc.blend = blend_mode_from(manifest.pipeline_blend);
    desc.sample_count = manifest.samples;
    desc.depth.test = manifest.pipeline_depth_test;
    desc.depth.write = manifest.pipeline_depth_write;
    desc.depth.compare = compare_op_from(manifest.pipeline_depth_compare);
    desc.cull = cull_mode_from(manifest.pipeline_cull);
    desc.topology =
        manifest.pipeline_topology == "line_list" || manifest.pipeline_topology == "line-list"
            ? rendering::rhi::PrimitiveTopology::LineList
            : rendering::rhi::PrimitiveTopology::TriangleList;
    return desc;
}

} // namespace tessera::element
