// SPDX-License-Identifier: MIT

#include "d3d12_resources.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace tessera::rendering::d3d12 {
namespace {

D3D12_RESOURCE_DESC buffer_desc(std::size_t size) {
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return desc;
}

rhi::MemoryCategory category_of(rhi::BufferUsage usage) {
    switch (usage) {
    case rhi::BufferUsage::Vertex:
        return rhi::MemoryCategory::Vertex;
    case rhi::BufferUsage::Index:
        return rhi::MemoryCategory::Index;
    case rhi::BufferUsage::Uniform:
        return rhi::MemoryCategory::Uniform;
    case rhi::BufferUsage::Staging:
        return rhi::MemoryCategory::Staging;
    case rhi::BufferUsage::Readback:
        return rhi::MemoryCategory::Readback;
    case rhi::BufferUsage::Storage:
        return rhi::MemoryCategory::Storage;
    }
    return rhi::MemoryCategory::Other;
}

} // namespace

DXGI_FORMAT dxgi_format(rhi::TextureFormat format) {
    switch (format) {
    case rhi::TextureFormat::R8G8B8A8Unorm:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case rhi::TextureFormat::R8Unorm:
        return DXGI_FORMAT_R8_UNORM;
    case rhi::TextureFormat::B8G8R8A8Unorm:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    case rhi::TextureFormat::R8G8B8A8Srgb:
        return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    case rhi::TextureFormat::B8G8R8A8Srgb:
        return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    case rhi::TextureFormat::Depth32Float:
        // RHI 1.28: a later slice here; UNKNOWN keeps the refusal loud (creation checks fail).
        return DXGI_FORMAT_UNKNOWN;
    }
    return DXGI_FORMAT_UNKNOWN;
}

void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource,
                D3D12_RESOURCE_STATES& tracked, D3D12_RESOURCE_STATES next) {
    if (tracked == next) {
        return;
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = resource;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = tracked;
    barrier.Transition.StateAfter = next;
    list->ResourceBarrier(1, &barrier);
    tracked = next;
}

D3d12Buffer::D3d12Buffer(D3d12Device& device, const rhi::BufferDesc& desc)
    : device_(device),
      size_(desc.size),
      usage_(desc.usage) {
    if (desc.size == 0) {
        throw std::invalid_argument("create_buffer: size must be non-zero");
    }
    const bool readback = desc.usage == rhi::BufferUsage::Readback;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = readback ? D3D12_HEAP_TYPE_READBACK : D3D12_HEAP_TYPE_UPLOAD;
    const D3D12_RESOURCE_DESC description = buffer_desc(desc.size);
    check_hr(device.d3d()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &description,
                                                   readback ? D3D12_RESOURCE_STATE_COPY_DEST
                                                            : D3D12_RESOURCE_STATE_GENERIC_READ,
                                                   nullptr, IID_PPV_ARGS(&resource_)),
             "CreateCommittedResource(buffer)");
    void* mapped = nullptr;
    check_hr(resource_->Map(0, nullptr, &mapped), "ID3D12Resource::Map");
    mapped_ = static_cast<std::uint8_t*>(mapped);
    device_.account(category_of(usage_), static_cast<std::int64_t>(size_));
}

D3d12Buffer::~D3d12Buffer() {
    device_.account(category_of(usage_), -static_cast<std::int64_t>(size_));
    // The GPU may still read it (a vertex buffer of a submitted frame), so release is deferred.
    if (mapped_ != nullptr) {
        resource_->Unmap(0, nullptr);
    }
    device_.retire(std::move(resource_));
}

void D3d12Buffer::write(const void* data, std::size_t size, std::size_t offset) {
    if (offset > size_ || size > size_ - offset) {
        throw std::out_of_range("Buffer::write: range lies outside the buffer");
    }
    if (size == 0) {
        return;
    }
    if (mapped_ == nullptr) {
        throw std::runtime_error("Buffer::write: the buffer cannot be mapped");
    }
    std::memcpy(mapped_ + offset, data, size);
}

void D3d12Buffer::read(void* data, std::size_t size, std::size_t offset) const {
    if (offset > size_ || size > size_ - offset) {
        throw std::out_of_range("Buffer::read: range lies outside the buffer");
    }
    if (size == 0) {
        return;
    }
    if (mapped_ == nullptr) {
        throw std::runtime_error("Buffer::read: the buffer cannot be mapped");
    }
    std::memcpy(data, mapped_ + offset, size);
}

void upload_texture_region(D3d12Device& device, ID3D12Resource* texture, rhi::TextureFormat format,
                           const rhi::TextureRegion& region, const void* data,
                           std::size_t row_pitch) {
    const std::size_t bytes = rhi::texture_format_bytes(format);
    const std::size_t row_bytes = static_cast<std::size_t>(region.width) * bytes;
    const std::size_t source_pitch = row_pitch != 0 ? row_pitch : row_bytes;
    const std::size_t pitch = rhi::aligned_texture_copy_pitch(region.width, format);

    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    const D3D12_RESOURCE_DESC description = buffer_desc(pitch * region.height);
    ComPtr<ID3D12Resource> staging;
    check_hr(device.d3d()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &description,
                                                   D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                   IID_PPV_ARGS(&staging)),
             "CreateCommittedResource(upload)");
    void* mapped = nullptr;
    check_hr(staging->Map(0, nullptr, &mapped), "ID3D12Resource::Map(upload)");
    const auto* source = static_cast<const std::uint8_t*>(data);
    auto* target = static_cast<std::uint8_t*>(mapped);
    for (std::uint32_t row = 0; row < region.height; ++row) {
        std::memcpy(target + row * pitch, source + row * source_pitch, row_bytes);
    }
    staging->Unmap(0, nullptr);

    ComPtr<ID3D12Resource> keep_texture(texture);
    device.submit_upload(
        [&](ID3D12GraphicsCommandList* list) {
            D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            transition(list, texture, state, D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION destination{};
            destination.pResource = texture;
            destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            destination.SubresourceIndex = 0;
            D3D12_TEXTURE_COPY_LOCATION origin{};
            origin.pResource = staging.Get();
            origin.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            origin.PlacedFootprint.Footprint.Format = dxgi_format(format);
            origin.PlacedFootprint.Footprint.Width = region.width;
            origin.PlacedFootprint.Footprint.Height = region.height;
            origin.PlacedFootprint.Footprint.Depth = 1;
            origin.PlacedFootprint.Footprint.RowPitch = static_cast<UINT>(pitch);
            list->CopyTextureRegion(&destination, region.x, region.y, 0, &origin, nullptr);
            transition(list, texture, state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        },
        {staging, keep_texture});
}

D3d12Texture::D3d12Texture(D3d12Device& device, const rhi::TextureDesc& desc)
    : device_(device),
      extent_(desc.extent),
      format_(desc.format),
      samples_(desc.sample_count),
      filter_(desc.filter),
      address_(desc.address),
      category_(desc.category) {
    if (desc.extent.width == 0 || desc.extent.height == 0) {
        throw std::invalid_argument("create_texture: extent must be non-zero");
    }
    if (!rhi::is_supported_sample_count(desc.sample_count)) {
        throw std::invalid_argument("create_texture: sample count must be 1 or 4");
    }
    if (!rhi::valid_texture_levels(desc)) {
        throw std::invalid_argument("create_texture: invalid mip level count");
    }
    if (desc.levels > 1) {
        throw std::runtime_error(
            "create_texture: mip chains are not supported (supports_texture_mipmaps is false)");
    }
    if (desc.sample_count > 1 && desc.pixels != nullptr) {
        throw std::invalid_argument("create_texture: pixels cannot be uploaded to a 4x texture");
    }
    if (desc.sample_count > 1 && !device.supports_sample_count(desc.format, desc.sample_count)) {
        throw std::runtime_error("create_texture: 4x sampling is not supported for this format");
    }

    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC description{};
    description.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    description.Width = desc.extent.width;
    description.Height = desc.extent.height;
    description.DepthOrArraySize = 1;
    description.MipLevels = 1;
    description.Format = dxgi_format(desc.format);
    description.SampleDesc.Count = desc.sample_count;
    description.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    description.Flags =
        desc.sample_count > 1 ? D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET : D3D12_RESOURCE_FLAG_NONE;
    check_hr(device.d3d()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &description,
                                                   desc.sample_count > 1
                                                       ? D3D12_RESOURCE_STATE_RENDER_TARGET
                                                       : D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                                                   nullptr, IID_PPV_ARGS(&resource_)),
             "CreateCommittedResource(texture)");
    bytes_ = static_cast<std::int64_t>(desc.extent.width) * desc.extent.height *
             static_cast<std::int64_t>(rhi::texture_format_bytes(desc.format)) * samples_;
    device_.account(category_, bytes_);

    if (samples_ == 1) {
        srv_ = device.cpu_srv_pool().allocate();
        has_srv_ = true;
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = description.Format;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels = 1;
        device.d3d()->CreateShaderResourceView(resource_.Get(), &view, srv_);
    }
    if (desc.pixels != nullptr) {
        upload_texture_region(device, resource_.Get(), format_,
                              rhi::TextureRegion{0, 0, extent_.width, extent_.height}, desc.pixels,
                              desc.row_pitch);
    }
}

D3d12Texture::~D3d12Texture() {
    device_.account(category_, -bytes_);
    if (has_srv_) {
        device_.cpu_srv_pool().release(srv_);
    }
    device_.retire(std::move(resource_));
}

void D3d12Texture::write(const void* data, std::size_t size) {
    if (samples_ > 1) {
        throw std::logic_error("Texture::write: a multisampled texture cannot be uploaded");
    }
    const std::size_t expected = static_cast<std::size_t>(extent_.width) * extent_.height *
                                 rhi::texture_format_bytes(format_);
    if (data == nullptr || size != expected) {
        throw std::invalid_argument("Texture::write: size does not match the texture");
    }
    upload_texture_region(device_, resource_.Get(), format_,
                          rhi::TextureRegion{0, 0, extent_.width, extent_.height}, data, 0);
}

void D3d12Texture::write_region(const rhi::TextureRegion& region, const void* data,
                                std::size_t row_pitch) {
    if (samples_ > 1) {
        throw std::logic_error("Texture::write_region: a multisampled texture cannot be uploaded");
    }
    const std::size_t pitch =
        rhi::checked_region_pitch(extent_, rhi::texture_format_bytes(format_), region, row_pitch);
    if (region.empty()) {
        return;
    }
    if (data == nullptr) {
        throw std::invalid_argument("Texture::write_region: data is null");
    }
    upload_texture_region(device_, resource_.Get(), format_, region, data, pitch);
}

} // namespace tessera::rendering::d3d12
