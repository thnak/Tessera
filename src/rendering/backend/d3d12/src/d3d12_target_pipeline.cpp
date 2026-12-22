// SPDX-License-Identifier: MIT

#include "d3d12_resources.hpp"
#include "d3d12_shader_registry.hpp"

#include <cstdint>
#include <stdexcept>
#include <string>

namespace tessera::rendering::d3d12 {
namespace {

D3D12_RESOURCE_DESC texture_desc(rhi::Extent2D extent, rhi::TextureFormat format,
                                 std::uint32_t samples) {
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = extent.width;
    desc.Height = extent.height;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = dxgi_format(format);
    desc.SampleDesc.Count = samples;
    desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    return desc;
}

DXGI_FORMAT vertex_format(rhi::VertexFormat format) {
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

D3D12_BLEND_DESC blend_desc(rhi::BlendMode mode) {
    D3D12_BLEND_DESC blend{};
    D3D12_RENDER_TARGET_BLEND_DESC& target = blend.RenderTarget[0];
    target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    target.BlendOp = D3D12_BLEND_OP_ADD;
    target.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    if (mode == rhi::BlendMode::None) {
        return blend;
    }
    target.BlendEnable = TRUE;
    // The same factors as the Vulkan and Metal backends (see metal_mapping.cpp, blend_state).
    switch (mode) {
    case rhi::BlendMode::Alpha:
        target.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        target.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        target.SrcBlendAlpha = D3D12_BLEND_ONE;
        target.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        break;
    case rhi::BlendMode::DestinationIn:
        target.SrcBlend = D3D12_BLEND_ZERO;
        target.DestBlend = D3D12_BLEND_SRC_ALPHA;
        target.SrcBlendAlpha = D3D12_BLEND_ZERO;
        target.DestBlendAlpha = D3D12_BLEND_SRC_ALPHA;
        break;
    case rhi::BlendMode::SourceOut:
    case rhi::BlendMode::Xor: {
        const D3D12_BLEND destination =
            mode == rhi::BlendMode::Xor ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_ZERO;
        target.SrcBlend = D3D12_BLEND_INV_DEST_ALPHA;
        target.DestBlend = destination;
        target.SrcBlendAlpha = D3D12_BLEND_INV_DEST_ALPHA;
        target.DestBlendAlpha = destination;
        break;
    }
    case rhi::BlendMode::DualSource:
    case rhi::BlendMode::None:
        break;
    }
    return blend;
}

std::wstring pipeline_cache_name(const rhi::PipelineDesc& desc) {
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&hash](std::uint64_t value) {
        for (int index = 0; index < 8; ++index) {
            hash ^= (value >> (index * 8)) & 0xFFU;
            hash *= 1099511628211ULL;
        }
    };
    for (const char character : desc.shader_id) {
        hash ^= static_cast<std::uint8_t>(character);
        hash *= 1099511628211ULL;
    }
    mix(static_cast<std::uint64_t>(desc.color_format));
    mix(static_cast<std::uint64_t>(desc.blend));
    mix(static_cast<std::uint64_t>(desc.sample_count));
    mix(static_cast<std::uint64_t>(desc.push_constant_size));
    mix(static_cast<std::uint64_t>(desc.vertex_layout.stride));
    mix(static_cast<std::uint64_t>(desc.vertex_layout.attribute_count));
    for (std::uint32_t index = 0; index < desc.vertex_layout.attribute_count; ++index) {
        const rhi::VertexAttribute& attribute = desc.vertex_layout.attributes[index];
        mix(static_cast<std::uint64_t>(attribute.location));
        mix(static_cast<std::uint64_t>(attribute.offset));
        mix(static_cast<std::uint64_t>(attribute.format));
    }
    mix(static_cast<std::uint64_t>(desc.texture_array));
    mix(static_cast<std::uint64_t>(desc.storage_buffer));
    mix(static_cast<std::uint64_t>(desc.second_sampled));
    mix(static_cast<std::uint64_t>(desc.nv12_sampled));
    mix(static_cast<std::uint64_t>(desc.depth.test));
    mix(static_cast<std::uint64_t>(desc.depth.write));
    mix(static_cast<std::uint64_t>(desc.depth.compare));
    mix(static_cast<std::uint64_t>(desc.cull));
    mix(static_cast<std::uint64_t>(desc.front_face));
    mix(static_cast<std::uint64_t>(desc.topology));
    constexpr wchar_t kHex[] = L"0123456789abcdef";
    std::wstring name = L"tessera-pipeline-";
    for (int shift = 60; shift >= 0; shift -= 4) {
        name.push_back(kHex[(hash >> shift) & 0xFU]);
    }
    return name;
}

} // namespace

D3d12RenderTarget::D3d12RenderTarget(D3d12Device& device, const rhi::RenderTargetDesc& desc)
    : image_state(kReadable),
      device_(device),
      extent_(desc.extent),
      format_(desc.format),
      samples_(desc.sample_count),
      filter_(desc.filter),
      address_(desc.address) {
    if (desc.extent.width == 0 || desc.extent.height == 0) {
        throw std::invalid_argument("create_render_target: extent must be non-zero");
    }
    // The draw-3D seam (RHI 1.28, ADR-099) is a later slice here: a depth request refuses instead
    // of returning a color-only target the caller believes has depth.
    if (desc.depth_attachment) {
        throw std::runtime_error("create_render_target: depth attachments are not implemented yet "
                                 "(draw3d_capabilities().depth_attachment is false)");
    }
    if (!rhi::is_supported_sample_count(desc.sample_count)) {
        throw std::invalid_argument("create_render_target: sample count must be 1 or 4");
    }
    if (!device.supports_sample_count(desc.format, desc.sample_count)) {
        throw std::runtime_error("create_render_target: this sample count is not supported");
    }
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    const D3D12_RESOURCE_DESC resolved = texture_desc(desc.extent, desc.format, 1);
    check_hr(device.d3d()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &resolved,
                                                   kReadable, nullptr, IID_PPV_ARGS(&image_)),
             "CreateCommittedResource(render target)");
    if (samples_ > 1) {
        const D3D12_RESOURCE_DESC multisample = texture_desc(desc.extent, desc.format, samples_);
        check_hr(device.d3d()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &multisample,
                                                       D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
                                                       IID_PPV_ARGS(&msaa_)),
                 "CreateCommittedResource(multisample target)");
    }
    bytes_ = static_cast<std::int64_t>(desc.extent.width) * desc.extent.height *
             static_cast<std::int64_t>(rhi::texture_format_bytes(desc.format)) *
             (samples_ > 1 ? static_cast<std::int64_t>(samples_) + 1 : 1);
    device_.account(rhi::MemoryCategory::RenderTarget, bytes_);
    create_views();
}

D3d12RenderTarget::D3d12RenderTarget(D3d12Device& device, ComPtr<ID3D12Resource> image,
                                     rhi::Extent2D extent, rhi::TextureFormat format)
    : image_state(D3D12_RESOURCE_STATE_PRESENT),
      device_(device),
      image_(std::move(image)),
      extent_(extent),
      format_(format),
      presentable_(true) {
    create_views();
}

void D3d12RenderTarget::create_views() {
    rtv_ = device_.cpu_rtv_pool().allocate();
    D3D12_RENDER_TARGET_VIEW_DESC view{};
    view.Format = dxgi_format(format_);
    view.ViewDimension =
        msaa_ != nullptr ? D3D12_RTV_DIMENSION_TEXTURE2DMS : D3D12_RTV_DIMENSION_TEXTURE2D;
    device_.d3d()->CreateRenderTargetView(render_resource(), &view, rtv_);
    if (!presentable_) {
        srv_ = device_.cpu_srv_pool().allocate();
        D3D12_SHADER_RESOURCE_VIEW_DESC sampled{};
        sampled.Format = dxgi_format(format_);
        sampled.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        sampled.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        sampled.Texture2D.MipLevels = 1;
        device_.d3d()->CreateShaderResourceView(image_.Get(), &sampled, srv_);
    }
}

D3d12RenderTarget::~D3d12RenderTarget() {
    device_.cpu_rtv_pool().release(rtv_);
    device_.cpu_srv_pool().release(srv_);
    if (presentable_) {
        // A swapchain image is released at once: ResizeBuffers needs every reference gone, and the
        // swapchain waits for the queue to drain before it drops its targets.
        return;
    }
    device_.account(rhi::MemoryCategory::RenderTarget, -bytes_);
    device_.retire(std::move(image_));
    device_.retire(std::move(msaa_));
}

D3d12Pipeline::D3d12Pipeline(D3d12Device& device, const rhi::PipelineDesc& desc)
    : samples_(desc.sample_count),
      stride_(desc.vertex_layout.stride),
      push_size_(desc.push_constant_size),
      texture_(false),
      storage_(false),
      storage_declared_(desc.storage_buffer),
      nv12_(desc.nv12_sampled) {
    if (desc.shader_id.empty()) {
        throw std::invalid_argument(
            "create_pipeline: the D3D12 backend resolves programs by PipelineDesc::shader_id");
    }
    if (!rhi::is_supported_sample_count(desc.sample_count)) {
        throw std::invalid_argument("create_pipeline: sample count must be 1 or 4");
    }
    if (!device.supports_sample_count(desc.color_format, desc.sample_count)) {
        throw std::runtime_error("create_pipeline: this sample count is not supported");
    }
    if (push_size_ % 4U != 0U || push_size_ > kMaxPushConstantBytes) {
        throw std::invalid_argument("create_pipeline: push constants must be a multiple of 4 "
                                    "bytes and at most 128");
    }
    if (desc.texture_array) {
        throw std::runtime_error("create_pipeline: texture arrays are not supported "
                                 "(texture_array_capacity is 0)");
    }
    if (desc.second_sampled) {
        // The root signature declares one sampled texture (RHI 1.27): the second sampled image
        // has no slot to bind into, so the request refuses instead of sampling the primary image
        // twice. The caller composites blended layers as `normal` (counted).
        throw std::runtime_error("create_pipeline: a second sampled image is not supported "
                                 "(supports_second_sampled_target is false)");
    }
    // The draw-3D seam (RHI 1.28, ADR-099) is a later slice here: depth/cull/topology state is
    // refused instead of being dropped, so no caller draws a mesh it believes is culled.
    if (desc.depth.test || desc.depth.write || desc.cull != static_cast<rhi::CullMode>(0) ||
        desc.topology != rhi::PrimitiveTopology::TriangleList) {
        throw std::runtime_error("create_pipeline: draw 3D is not implemented on this device yet "
                                 "(draw3d_capabilities() is all false)");
    }
    if (desc.blend == rhi::BlendMode::DualSource) {
        throw std::runtime_error("create_pipeline: dual-source blending is not supported "
                                 "(supports_dual_source_blend is false)");
    }
    const DxilProgram* program = find_dxil_program(desc.shader_id);
    if (program == nullptr) {
        throw std::runtime_error("create_pipeline: no DXIL for shader id '" +
                                 std::string(desc.shader_id) +
                                 "' (configure with TESSERA_SHADER_CROSS=ON and a signing dxc)");
    }
    // A layout may declare the record buffer without the program reading it (the glass programs
    // share the batched2d layout on Vulkan); the flag then only permits the bind.
    texture_ = program->texture;
    storage_ = program->storage;
    if (nv12_ != program->chroma) {
        throw std::invalid_argument("create_pipeline: nv12_sampled does not match the program '" +
                                    std::string(desc.shader_id) + "'");
    }

    root_ = device.root_signature(push_size_, texture_, storage_, nv12_);
    UINT next = 0;
    if (push_size_ > 0) {
        constants_index = next++;
    }
    if (texture_) {
        texture_index = next++;
        sampler_index = next++;
    }
    if (storage_) {
        storage_index = next++;
    }
    if (nv12_) {
        chroma_index = next++;
    }

    std::vector<D3D12_INPUT_ELEMENT_DESC> elements;
    for (std::uint32_t index = 0; index < desc.vertex_layout.attribute_count; ++index) {
        const rhi::VertexAttribute& attribute = desc.vertex_layout.attributes[index];
        D3D12_INPUT_ELEMENT_DESC element{};
        element.SemanticName = "TEXCOORD";
        element.SemanticIndex = attribute.location;
        element.Format = vertex_format(attribute.format);
        element.InputSlot = 0;
        element.AlignedByteOffset = attribute.offset;
        element.InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
        elements.push_back(element);
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC state{};
    state.pRootSignature = root_.Get();
    state.VS = {program->vertex, program->vertex_size};
    state.PS = {program->pixel, program->pixel_size};
    state.BlendState = blend_desc(desc.blend);
    state.SampleMask = 0xFFFFFFFFu;
    state.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    state.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    state.RasterizerState.DepthClipEnable = TRUE;
    state.InputLayout = {elements.empty() ? nullptr : elements.data(),
                         static_cast<UINT>(elements.size())};
    state.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    state.NumRenderTargets = 1;
    state.RTVFormats[0] = dxgi_format(desc.color_format);
    state.SampleDesc.Count = desc.sample_count;
    const std::wstring cache_name = pipeline_cache_name(desc);
    ID3D12PipelineLibrary* library = device.pipeline_library();
    if (library != nullptr &&
        library->LoadGraphicsPipeline(cache_name.c_str(), &state, IID_PPV_ARGS(&state_)) == S_OK) {
        return;
    }
    check_hr(device.d3d()->CreateGraphicsPipelineState(&state, IID_PPV_ARGS(&state_)),
             "CreateGraphicsPipelineState");
    if (library != nullptr) {
        (void)library->StorePipeline(cache_name.c_str(), state_.Get());
    }
}

} // namespace tessera::rendering::d3d12
