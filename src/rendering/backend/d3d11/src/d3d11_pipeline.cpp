// SPDX-License-Identifier: MIT

#include "d3d11_pipeline.hpp"
#include "d3d11_shader_registry.hpp"

#include <stdexcept>
#include <string>
#include <vector>

namespace tessera::rendering::d3d11 {
namespace {

// The same ceiling as the Vulkan and D3D12 backends (a push-constant block is at most 128 bytes).
constexpr std::uint32_t kMaxPushConstantBytes = 128;

DXGI_FORMAT attribute_format(rhi::VertexFormat format) {
    switch (format) {
    case rhi::VertexFormat::Float:
        return DXGI_FORMAT_R32_FLOAT;
    case rhi::VertexFormat::Float2:
        return DXGI_FORMAT_R32G32_FLOAT;
    case rhi::VertexFormat::Float3:
        return DXGI_FORMAT_R32G32B32_FLOAT;
    case rhi::VertexFormat::Float4:
        return DXGI_FORMAT_R32G32B32A32_FLOAT;
    case rhi::VertexFormat::UByte4Norm:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case rhi::VertexFormat::UInt:
        return DXGI_FORMAT_R32_UINT;
    }
    return DXGI_FORMAT_UNKNOWN;
}

// The same factors as the Vulkan, Metal and D3D12 backends.
D3D11_RENDER_TARGET_BLEND_DESC blend_target(rhi::BlendMode mode) {
    D3D11_RENDER_TARGET_BLEND_DESC target{};
    target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    target.BlendOp = D3D11_BLEND_OP_ADD;
    target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    target.SrcBlend = D3D11_BLEND_ONE;
    target.DestBlend = D3D11_BLEND_ZERO;
    target.SrcBlendAlpha = D3D11_BLEND_ONE;
    target.DestBlendAlpha = D3D11_BLEND_ZERO;
    if (mode == rhi::BlendMode::None) {
        return target;
    }
    target.BlendEnable = TRUE;
    switch (mode) {
    case rhi::BlendMode::Alpha:
        target.SrcBlend = D3D11_BLEND_SRC_ALPHA;
        target.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        target.SrcBlendAlpha = D3D11_BLEND_ONE;
        target.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        break;
    case rhi::BlendMode::DestinationIn:
        target.SrcBlend = D3D11_BLEND_ZERO;
        target.DestBlend = D3D11_BLEND_SRC_ALPHA;
        target.SrcBlendAlpha = D3D11_BLEND_ZERO;
        target.DestBlendAlpha = D3D11_BLEND_SRC_ALPHA;
        break;
    case rhi::BlendMode::SourceOut:
    case rhi::BlendMode::Xor: {
        const D3D11_BLEND destination =
            mode == rhi::BlendMode::Xor ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_ZERO;
        target.SrcBlend = D3D11_BLEND_INV_DEST_ALPHA;
        target.DestBlend = destination;
        target.SrcBlendAlpha = D3D11_BLEND_INV_DEST_ALPHA;
        target.DestBlendAlpha = destination;
        break;
    }
    case rhi::BlendMode::DualSource:
        // Per-channel coverage: `src0 * src1 + dst * (1 - src1)`. Vulkan applies the SRC1 colour
        // factors to the alpha attachment too, where a colour factor reads the alpha component of
        // src1; D3D11 forbids colour factors in the alpha blend, and SRC1_ALPHA is the same value.
        target.SrcBlend = D3D11_BLEND_SRC1_COLOR;
        target.DestBlend = D3D11_BLEND_INV_SRC1_COLOR;
        target.SrcBlendAlpha = D3D11_BLEND_SRC1_ALPHA;
        target.DestBlendAlpha = D3D11_BLEND_INV_SRC1_ALPHA;
        break;
    case rhi::BlendMode::None:
        break;
    }
    return target;
}

} // namespace

D3d11Pipeline::D3d11Pipeline(D3d11Device& device, const rhi::PipelineDesc& desc)
    : push_size_(desc.push_constant_size),
      samples_(desc.sample_count) {
    if (!rhi::is_supported_sample_count(desc.sample_count)) {
        throw std::invalid_argument("create_pipeline: sample count must be 1 or 4");
    }
    if (!device.supports_sample_count(desc.color_format, desc.sample_count)) {
        throw std::runtime_error("create_pipeline: this sample count is not supported");
    }
    if (desc.push_constant_size % 4 != 0 || desc.push_constant_size > kMaxPushConstantBytes) {
        throw std::invalid_argument("create_pipeline: push constants must be a multiple of 4 "
                                    "bytes and at most 128");
    }
    if (desc.texture_array) {
        throw std::runtime_error("create_pipeline: texture arrays are not supported "
                                 "(texture_array_capacity() is 0)");
    }
    if (desc.second_sampled) {
        throw std::runtime_error("create_pipeline: a second sampled image is not supported "
                                 "(supports_second_sampled_target() is false)");
    }
    if (desc.depth.test || desc.depth.write || desc.cull != rhi::CullMode::None ||
        desc.topology != rhi::PrimitiveTopology::TriangleList) {
        throw std::runtime_error("create_pipeline: draw 3D is not implemented on this device yet "
                                 "(draw3d_capabilities() is all false)");
    }
    if (desc.blend == rhi::BlendMode::DualSource && !device.supports_dual_source_blend()) {
        throw std::runtime_error("create_pipeline: dual-source blending is not supported "
                                 "(supports_dual_source_blend() is false)");
    }
    // An empty layout is valid: a fullscreen triangle generated from SV_VertexID reads no buffer.
    const bool has_attributes = desc.vertex_layout.attribute_count != 0;
    if (has_attributes &&
        (desc.vertex_layout.stride == 0 || desc.vertex_layout.attributes == nullptr)) {
        throw std::invalid_argument("create_pipeline: the vertex layout is malformed");
    }
    const DxbcProgram* program = find_dxbc_program(desc.shader_id);
    if (program == nullptr) {
        throw std::runtime_error("create_pipeline: no DXBC for shader id '" +
                                 std::string(desc.shader_id) +
                                 "' (D3D11 consumes DXBC by shader id; configure with "
                                 "TESSERA_SHADER_CROSS=ON)");
    }
    // A layout may declare the storage set even when this program never reads it (glass_blur does
    // not): the declaration only keeps layouts compatible, and D3D11 has no layout to mismatch.
    storage_ = desc.storage_buffer;
    texture_ = program->texture;
    stride_ = has_attributes ? desc.vertex_layout.stride : 0;

    ID3D11Device* d3d = device.d3d();
    check_hr(d3d->CreateVertexShader(program->vertex, program->vertex_size, nullptr, &vs_),
             "CreateVertexShader");
    check_hr(d3d->CreatePixelShader(program->pixel, program->pixel_size, nullptr, &ps_),
             "CreatePixelShader");

    std::vector<D3D11_INPUT_ELEMENT_DESC> elements(desc.vertex_layout.attribute_count);
    // No attributes: leave layout_ null, which IASetInputLayout accepts.
    for (std::uint32_t index = 0; index < desc.vertex_layout.attribute_count; ++index) {
        const rhi::VertexAttribute& attribute = desc.vertex_layout.attributes[index];
        elements[index] = {"TEXCOORD", attribute.location, attribute_format(attribute.format),
                           0,          attribute.offset,   D3D11_INPUT_PER_VERTEX_DATA,
                           0};
    }
    if (has_attributes) {
        check_hr(d3d->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()),
                                        program->vertex, program->vertex_size, &layout_),
                 "CreateInputLayout");
    }

    D3D11_BLEND_DESC blend{};
    blend.RenderTarget[0] = blend_target(desc.blend);
    check_hr(d3d->CreateBlendState(&blend, &blend_), "CreateBlendState");

    D3D11_RASTERIZER_DESC raster{};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.DepthClipEnable = TRUE;
    raster.ScissorEnable = TRUE;
    check_hr(d3d->CreateRasterizerState(&raster, &raster_), "CreateRasterizerState");

    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable = FALSE;
    depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
    check_hr(d3d->CreateDepthStencilState(&depth, &depth_), "CreateDepthStencilState");
}

} // namespace tessera::rendering::d3d11
