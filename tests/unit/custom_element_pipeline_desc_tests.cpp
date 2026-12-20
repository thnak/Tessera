// SPDX-License-Identifier: MIT
//
// The element manifest's `rhi::PipelineDesc` (issue #1137, docs/specs/custom-elements-v1.md
// sections 3 and 6): the resolved add-on shader and every pipeline state string map onto the RHI
// descriptor the element creates its pipeline from. No device: this pins the plain-data mapping.

#include "tessera/element/manifest.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace {

namespace element = tessera::element;
namespace rhi = tessera::rendering::rhi;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

} // namespace

int main() {
    constexpr std::uint32_t kVertex[] = {0x07230203U};
    constexpr std::uint32_t kFragment[] = {0x07230203U, 0U};

    element::ElementManifest manifest;
    manifest.shader_pipeline.shader_id = "acme.uvgradient";
    manifest.shader_pipeline.vertex_spirv = kVertex;
    manifest.shader_pipeline.vertex_spirv_bytes = sizeof(kVertex);
    manifest.shader_pipeline.fragment_spirv = kFragment;
    manifest.shader_pipeline.fragment_spirv_bytes = sizeof(kFragment);
    manifest.shader_pipeline.vertex_attributes = {
        rhi::VertexAttribute{0, 0, rhi::VertexFormat::Float2},
        rhi::VertexAttribute{1, 8, rhi::VertexFormat::Float4},
    };
    manifest.shader_pipeline.vertex_stride = 24;
    manifest.shader_pipeline.push_constant_size = 16;
    manifest.pipeline_topology = "line_list";
    manifest.pipeline_blend = "opaque";
    manifest.pipeline_cull = "back";
    manifest.pipeline_depth_compare = "less_equal";
    manifest.pipeline_depth_test = true;
    manifest.pipeline_depth_write = true;
    manifest.samples = 4;

    const rhi::PipelineDesc desc = element::pipeline_desc(manifest);
    check(desc.shader_id == "acme.uvgradient", "the shader id comes from the resolved pipeline");
    check(desc.vertex_spirv == kVertex && desc.vertex_spirv_size == sizeof(kVertex),
          "the vertex SPIR-V words and byte size pass through");
    check(desc.fragment_spirv == kFragment && desc.fragment_spirv_size == sizeof(kFragment),
          "the fragment SPIR-V words and byte size pass through");
    check(desc.vertex_layout.stride == 24 && desc.vertex_layout.attribute_count == 2 &&
              desc.vertex_layout.attributes == manifest.shader_pipeline.vertex_attributes.data(),
          "the vertex layout borrows the manifest's packed attributes");
    check(desc.push_constant_size == 16, "the push-constant size comes from the shader manifest");
    check(desc.topology == rhi::PrimitiveTopology::LineList, "`line_list` maps to LineList");
    check(desc.blend == rhi::BlendMode::None, "`opaque` maps to no blending");
    check(desc.cull == rhi::CullMode::Back, "`back` maps to Back culling");
    check(desc.depth.test && desc.depth.write && desc.depth.compare == rhi::CompareOp::LessEqual,
          "depth test/write and `less_equal` map to the depth state");
    check(desc.color_format == rhi::TextureFormat::R8G8B8A8Unorm,
          "the one accepted render format maps to R8G8B8A8Unorm");
    check(desc.sample_count == 4, "the render sample count passes through");

    // Defaults: the RHI conventions are kept rather than inventing element-only defaults.
    element::ElementManifest defaults;
    const rhi::PipelineDesc plain = element::pipeline_desc(defaults);
    check(plain.shader_id.empty() && plain.vertex_spirv == nullptr,
          "an unresolved (framework) pipeline leaves the shader fields empty");
    check(plain.topology == rhi::PrimitiveTopology::TriangleList &&
              plain.blend == rhi::BlendMode::Alpha && plain.cull == rhi::CullMode::None &&
              plain.depth.compare == rhi::CompareOp::Less && !plain.depth.test &&
              !plain.depth.write,
          "empty pipeline strings keep the RHI descriptor defaults");

    if (failures != 0) {
        tessera::testing::err() << "custom_element_pipeline_desc: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "custom_element_pipeline_desc: ok\n";
    return 0;
}
