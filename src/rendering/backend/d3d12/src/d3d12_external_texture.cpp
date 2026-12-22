// SPDX-License-Identifier: MIT
//
// RHI 1.35 (issue #1302): external texture import for the D3D12 backend. A shared NT handle from a
// D3D11 (or D3D12) producer is opened with ID3D12Device::OpenSharedHandle, sampled through an SRV
// (two plane SRVs for NV12), and synchronized with the producer's shared fence through the command
// queue's Wait/Signal around the submission that uses it, which is GPU-side and never blocks the
// CPU. The resource rests in COMMON between submissions and is promoted to a shader resource by the
// first sample, so a use records no barrier.

#include "d3d12_command_list.hpp"
#include "d3d12_resources.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <utility>

namespace tessera::rendering::d3d12 {
namespace {

[[nodiscard]] bool format_supported(const rhi::ExternalTextureCaps& caps,
                                    rhi::ExternalTextureFormat format) {
    switch (format) {
    case rhi::ExternalTextureFormat::Bgra8Unorm:
        return caps.bgra8;
    case rhi::ExternalTextureFormat::Rgba8Unorm:
        return caps.rgba8;
    case rhi::ExternalTextureFormat::Nv12:
        return caps.nv12;
    }
    return false;
}

// One plane of the imported resource as a 2D SRV, copied from a CPU descriptor. `plane` is 0 for a
// single-plane texture and the NV12 plane slice (0 = Y, 1 = UV) otherwise; D3D12 reads the two
// planes of an NV12 resource through `Format` + `PlaneSlice`.
void create_plane_srv(ID3D12Device* device, D3D12_CPU_DESCRIPTOR_HANDLE destination,
                      ID3D12Resource* resource, DXGI_FORMAT format, UINT plane) {
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = format;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MostDetailedMip = 0;
    srv.Texture2D.MipLevels = 1;
    srv.Texture2D.PlaneSlice = plane;
    device->CreateShaderResourceView(resource, &srv, destination);
}

} // namespace

D3d12ExternalTexture::D3d12ExternalTexture(D3d12Device& device, rhi::ExternalTextureDesc desc,
                                           ComPtr<ID3D12Resource> resource,
                                           std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 2> srvs,
                                           std::uint32_t srv_count, ComPtr<ID3D12Fence> fence)
    : device_(device),
      desc_(desc),
      resource_(std::move(resource)),
      srvs_(srvs),
      srv_count_(srv_count),
      fence_(std::move(fence)) {}

D3d12ExternalTexture::~D3d12ExternalTexture() {
    for (std::uint32_t index = 0; index < srv_count_; ++index) {
        device_.cpu_srv_pool().release(srvs_[index]);
    }
    // A submission may still sample the resource; the bound descriptors are copies in the ring.
    device_.retire(std::move(resource_));
    device_.retire(std::move(fence_));
}

void D3d12ExternalTexture::acquire(std::uint64_t producer_value) {
    if (fence_ != nullptr) {
        edges_.acquire(producer_value);
    }
}

std::uint64_t D3d12ExternalTexture::release() {
    return edges_.release(); // 0 without a fence: nothing was acquired
}

std::expected<std::unique_ptr<rhi::ExternalTexture>, rhi::ExternalTextureError>
D3d12Device::import_external_texture(const rhi::ExternalTextureDesc& desc) {
    if (!rhi::valid_external_texture_desc(desc)) {
        return std::unexpected(rhi::ExternalTextureError::InvalidArgument);
    }
    if (desc.usage != rhi::ExternalTextureUsage::Sampled) {
        return std::unexpected(rhi::ExternalTextureError::SampledOnly);
    }
    if (lost()) {
        return std::unexpected(rhi::ExternalTextureError::DeviceLost);
    }
    const rhi::ExternalTextureCaps caps = external_texture_caps();
    const bool handle_supported =
        desc.handle_type == rhi::ExternalHandleType::D3D11Texture    ? caps.d3d11_texture
        : desc.handle_type == rhi::ExternalHandleType::D3D12Resource ? caps.d3d12_resource
                                                                     : false;
    if (!handle_supported || !format_supported(caps, desc.format)) {
        return std::unexpected(rhi::ExternalTextureError::Unsupported);
    }
    if (desc.fence_type != rhi::ExternalFenceType::None && !caps.fence_sync) {
        return std::unexpected(rhi::ExternalTextureError::Unsupported);
    }

    const HANDLE texture_handle =
        reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(desc.handle));
    ComPtr<ID3D12Resource> resource;
    if (FAILED(device_->OpenSharedHandle(texture_handle, IID_PPV_ARGS(&resource)))) {
        return std::unexpected(rhi::ExternalTextureError::Backend);
    }

    std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 2> srvs{};
    std::uint32_t srv_count = 0;
    const auto release_srvs = [&] {
        for (std::uint32_t index = 0; index < srv_count; ++index) {
            srv_pool_.release(srvs[index]);
        }
        srv_count = 0;
    };
    try {
        srvs[0] = srv_pool_.allocate();
        srv_count = 1;
        if (desc.format == rhi::ExternalTextureFormat::Nv12) {
            srvs[1] = srv_pool_.allocate();
            srv_count = 2;
            create_plane_srv(device_.Get(), srvs[0], resource.Get(), DXGI_FORMAT_R8_UNORM, 0);
            create_plane_srv(device_.Get(), srvs[1], resource.Get(), DXGI_FORMAT_R8G8_UNORM, 1);
        } else {
            const DXGI_FORMAT format = desc.format == rhi::ExternalTextureFormat::Bgra8Unorm
                                           ? DXGI_FORMAT_B8G8R8A8_UNORM
                                           : DXGI_FORMAT_R8G8B8A8_UNORM;
            create_plane_srv(device_.Get(), srvs[0], resource.Get(), format, 0);
        }
    } catch (...) {
        release_srvs();
        return std::unexpected(rhi::ExternalTextureError::Backend);
    }

    ComPtr<ID3D12Fence> fence;
    if (desc.fence_type == rhi::ExternalFenceType::D3D12Fence) {
        const HANDLE fence_handle =
            reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(desc.fence_handle));
        if (FAILED(device_->OpenSharedHandle(fence_handle, IID_PPV_ARGS(&fence)))) {
            release_srvs();
            return std::unexpected(rhi::ExternalTextureError::Backend);
        }
    }
    return std::make_unique<D3d12ExternalTexture>(*this, desc, std::move(resource), srvs, srv_count,
                                                  std::move(fence));
}

void D3d12CommandList::use_external_texture(const rhi::ExternalTexture& texture) {
    require_recording("use_external_texture");
    const auto& external = static_cast<const D3d12ExternalTexture&>(texture);
    const auto used = std::span(externals_).first(external_count_);
    if (std::ranges::find(used, &external) != used.end()) {
        return;
    }
    if (external_count_ == externals_.size()) {
        throw std::runtime_error("use_external_texture: more than 16 external textures in one "
                                 "command list");
    }
    externals_[external_count_++] = &external;
}

void D3d12CommandList::bind_external_texture(std::uint32_t slot,
                                             const rhi::ExternalTexture& texture) {
    require_recording("bind_external_texture");
    if (pipeline_ == nullptr) {
        throw std::runtime_error("bind_external_texture: missing pipeline");
    }
    if (slot != 0) {
        throw std::invalid_argument(
            "bind_external_texture: the layout declares the sampled image at slot 0 only");
    }
    const auto& external = static_cast<const D3d12ExternalTexture&>(texture);
    const bool nv12 = external.format() == rhi::ExternalTextureFormat::Nv12;
    if (nv12 != pipeline_->samples_nv12()) {
        throw std::logic_error("bind_external_texture: an NV12 texture and a pipeline created with "
                               "nv12_sampled need each other");
    }
    use_external_texture(texture);
    if (nv12) {
        chroma_gpu_ = device_.allocate_srv(external.chroma_srv());
        chroma_bound_ = true;
    }
    // The video sampler the import chose: linear filtering, clamp-to-edge.
    set_sampled(external.srv(), rhi::Filter::Linear, rhi::AddressMode::ClampToEdge);
    // The external texture occupies the slot the sampled target had, like bind_texture.
    sampled_target_ = nullptr;
}

} // namespace tessera::rendering::d3d12
