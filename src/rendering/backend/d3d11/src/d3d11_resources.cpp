// SPDX-License-Identifier: MIT

#include "d3d11_resources.hpp"

#include <cstring>
#include <stdexcept>

namespace tessera::rendering::d3d11 {

namespace {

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
        // Never a created Texture (RHI 1.28); the 3D slice maps it for render targets.
        return DXGI_FORMAT_UNKNOWN;
    }
    return DXGI_FORMAT_UNKNOWN;
}

ComPtr<ID3D11SamplerState> make_sampler(D3d11Device& device, rhi::Filter filter,
                                        rhi::AddressMode address) {
    D3D11_SAMPLER_DESC desc{};
    desc.Filter = filter == rhi::Filter::Linear ? D3D11_FILTER_MIN_MAG_MIP_LINEAR
                                                : D3D11_FILTER_MIN_MAG_MIP_POINT;
    const D3D11_TEXTURE_ADDRESS_MODE mode = address == rhi::AddressMode::Repeat
                                                ? D3D11_TEXTURE_ADDRESS_WRAP
                                                : D3D11_TEXTURE_ADDRESS_CLAMP;
    desc.AddressU = mode;
    desc.AddressV = mode;
    desc.AddressW = mode;
    desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
    desc.MaxLOD = D3D11_FLOAT32_MAX;
    ComPtr<ID3D11SamplerState> sampler;
    check_hr(device.d3d()->CreateSamplerState(&desc, &sampler), "CreateSamplerState");
    return sampler;
}

D3d11Buffer::D3d11Buffer(D3d11Device& device, const rhi::BufferDesc& desc)
    : device_(device),
      size_(desc.size),
      usage_(desc.usage) {
    if (desc.size == 0) {
        throw std::invalid_argument("create_buffer: size must be non-zero");
    }
    if (desc.size > 0x7FFFFFFFU) {
        throw std::invalid_argument("create_buffer: size exceeds the D3D11 buffer limit");
    }
    const bool host_only =
        desc.usage == rhi::BufferUsage::Staging || desc.usage == rhi::BufferUsage::Readback;
    if (desc.usage == rhi::BufferUsage::Storage && desc.gpu_read_write) {
        throw std::runtime_error(
            "create_buffer: read/write storage buffers need compute, which "
            "the D3D11 backend does not provide (supports_compute() is false)");
    }
    D3D11_BUFFER_DESC description{};
    // Constant buffers are sized in 16-byte registers; raw views in 4-byte words.
    description.ByteWidth = static_cast<UINT>((desc.size + 15U) & ~std::size_t{15U});
    if (host_only) {
        description.Usage = D3D11_USAGE_STAGING;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE;
    } else {
        description.Usage = D3D11_USAGE_DEFAULT;
        switch (desc.usage) {
        case rhi::BufferUsage::Vertex:
            description.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            break;
        case rhi::BufferUsage::Index:
            description.BindFlags = D3D11_BIND_INDEX_BUFFER;
            break;
        case rhi::BufferUsage::Uniform:
            description.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            break;
        case rhi::BufferUsage::Storage:
            description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            description.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
            break;
        default:
            break;
        }
        shadow_.assign(description.ByteWidth, 0);
    }
    check_hr(device.d3d()->CreateBuffer(&description, nullptr, &buffer_), "CreateBuffer");
    device_.account(category_of(usage_), static_cast<std::int64_t>(size_));
    if (desc.usage == rhi::BufferUsage::Storage) {
        D3D11_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R32_TYPELESS;
        view.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
        view.BufferEx.NumElements = description.ByteWidth / 4;
        view.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
        check_hr(device.d3d()->CreateShaderResourceView(buffer_.Get(), &view, &srv_),
                 "CreateShaderResourceView(storage buffer)");
    }
}

D3d11Buffer::~D3d11Buffer() {
    device_.account(category_of(usage_), -static_cast<std::int64_t>(size_));
}

void D3d11Buffer::write(const void* data, std::size_t size, std::size_t offset) {
    if (offset > size_ || size > size_ - offset) {
        throw std::out_of_range("Buffer::write: range lies outside the buffer");
    }
    if (size == 0) {
        return;
    }
    const auto guard = device_.lock();
    if (shadow_.empty()) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check_hr(device_.context()->Map(buffer_.Get(), 0, D3D11_MAP_READ_WRITE, 0, &mapped),
                 "ID3D11DeviceContext::Map(buffer)");
        std::memcpy(static_cast<std::uint8_t*>(mapped.pData) + offset, data, size);
        device_.context()->Unmap(buffer_.Get(), 0);
        return;
    }
    std::memcpy(shadow_.data() + offset, data, size);
    if (usage_ == rhi::BufferUsage::Uniform) {
        // A constant buffer cannot be partially updated on the 11_0 runtime: send it whole.
        device_.context()->UpdateSubresource(buffer_.Get(), 0, nullptr, shadow_.data(), 0, 0);
        return;
    }
    D3D11_BOX box{};
    box.left = static_cast<UINT>(offset);
    box.right = static_cast<UINT>(offset + size);
    box.bottom = 1;
    box.back = 1;
    device_.context()->UpdateSubresource(buffer_.Get(), 0, &box, data, 0, 0);
}

void D3d11Buffer::read(void* data, std::size_t size, std::size_t offset) const {
    if (offset > size_ || size > size_ - offset) {
        throw std::out_of_range("Buffer::read: range lies outside the buffer");
    }
    if (size == 0) {
        return;
    }
    if (!shadow_.empty()) {
        std::memcpy(data, shadow_.data() + offset, size);
        return;
    }
    const auto guard = device_.lock();
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check_hr(device_.context()->Map(buffer_.Get(), 0, D3D11_MAP_READ, 0, &mapped),
             "ID3D11DeviceContext::Map(buffer)");
    std::memcpy(data, static_cast<const std::uint8_t*>(mapped.pData) + offset, size);
    device_.context()->Unmap(buffer_.Get(), 0);
}

D3d11Texture::~D3d11Texture() {
    device_.account(category_, -bytes_);
}

D3d11Texture::D3d11Texture(D3d11Device& device, const rhi::TextureDesc& desc)
    : device_(device),
      extent_(desc.extent),
      format_(desc.format),
      samples_(desc.sample_count),
      levels_(desc.levels),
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
    if (desc.format == rhi::TextureFormat::Depth32Float) {
        throw std::invalid_argument("create_texture: Depth32Float is a render target format");
    }
    if (desc.sample_count > 1 && desc.pixels != nullptr) {
        throw std::invalid_argument("create_texture: pixels cannot be uploaded to a 4x texture");
    }
    if (desc.sample_count > 1 && !device.supports_sample_count(desc.format, desc.sample_count)) {
        throw std::runtime_error("create_texture: this sample count is not supported");
    }
    D3D11_TEXTURE2D_DESC description{};
    description.Width = desc.extent.width;
    description.Height = desc.extent.height;
    description.MipLevels = desc.levels;
    description.ArraySize = 1;
    description.Format = dxgi_format(desc.format);
    description.SampleDesc.Count = desc.sample_count;
    description.Usage = D3D11_USAGE_DEFAULT;
    if (desc.sample_count > 1) {
        // A multisampled texture is a render-target style resource: the 2D pipeline never samples
        // it.
        description.BindFlags = D3D11_BIND_RENDER_TARGET;
    } else {
        description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (desc.levels > 1) {
            // GenerateMips needs a render-target-capable shader resource.
            description.BindFlags |= D3D11_BIND_RENDER_TARGET;
            description.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        }
    }

    const std::size_t bytes = rhi::texture_format_bytes(desc.format);
    const UINT pitch =
        static_cast<UINT>(desc.row_pitch != 0 ? desc.row_pitch : desc.extent.width * bytes);
    D3D11_SUBRESOURCE_DATA initial{};
    initial.pSysMem = desc.pixels;
    initial.SysMemPitch = pitch;
    // A mip chain is built from level 0 by GenerateMips, so it is created empty and uploaded.
    const bool initial_data = desc.pixels != nullptr && desc.levels == 1;
    check_hr(
        device.d3d()->CreateTexture2D(&description, initial_data ? &initial : nullptr, &texture_),
        "CreateTexture2D");
    // A full chain is 4/3 of its base level; images are estimates (extent x texel x samples).
    bytes_ = static_cast<std::int64_t>(desc.extent.width) * desc.extent.height *
             static_cast<std::int64_t>(rhi::texture_format_bytes(desc.format)) * desc.sample_count;
    if (desc.levels > 1) {
        bytes_ += bytes_ / 3;
    }
    device_.account(category_, bytes_);
    if (desc.sample_count == 1) {
        check_hr(device.d3d()->CreateShaderResourceView(texture_.Get(), nullptr, &srv_),
                 "CreateShaderResourceView");
        sampler_ = make_sampler(device, desc.filter, desc.address);
    }
    if (desc.levels > 1) {
        const auto guard = device.lock();
        device.context()->UpdateSubresource(texture_.Get(), 0, nullptr, desc.pixels, pitch, 0);
        device.context()->GenerateMips(srv_.Get());
    }
}

void D3d11Texture::write(const void* data, std::size_t size) {
    if (samples_ > 1 || levels_ > 1) {
        throw std::invalid_argument(
            "Texture::write: only a 1-sample, single-level texture can be written");
    }
    const std::size_t expected = static_cast<std::size_t>(extent_.width) * extent_.height *
                                 rhi::texture_format_bytes(format_);
    if (data == nullptr || size != expected) {
        throw std::invalid_argument("Texture::write: data must be one tightly packed image");
    }
    const auto guard = device_.lock();
    device_.context()->UpdateSubresource(
        texture_.Get(), 0, nullptr, data,
        static_cast<UINT>(extent_.width * rhi::texture_format_bytes(format_)), 0);
}

void D3d11Texture::write_region(const rhi::TextureRegion& region, const void* data,
                                std::size_t row_pitch) {
    if (samples_ > 1 || levels_ > 1) {
        throw std::invalid_argument(
            "Texture::write_region: only a 1-sample, single-level texture can be written");
    }
    const std::size_t bytes = rhi::texture_format_bytes(format_);
    const std::size_t pitch = rhi::checked_region_pitch(extent_, bytes, region, row_pitch);
    if (region.empty()) {
        return;
    }
    if (data == nullptr) {
        throw std::invalid_argument("Texture::write_region: data is null");
    }
    D3D11_BOX box{};
    box.left = region.x;
    box.top = region.y;
    box.right = region.x + region.width;
    box.bottom = region.y + region.height;
    box.front = 0;
    box.back = 1;
    const auto guard = device_.lock();
    device_.context()->UpdateSubresource(texture_.Get(), 0, &box, data, static_cast<UINT>(pitch),
                                         0);
}

std::vector<std::uint8_t> debug_read_texture(rhi::Device& device, const rhi::Texture& texture) {
    if (device.backend() != rhi::Backend::D3D11) {
        throw std::invalid_argument("debug_read_texture: not a D3D11 device");
    }
    auto& d3d = static_cast<D3d11Device&>(device);
    const auto& source = static_cast<const D3d11Texture&>(texture);
    D3D11_TEXTURE2D_DESC description{};
    source.resource()->GetDesc(&description);
    description.Usage = D3D11_USAGE_STAGING;
    description.BindFlags = 0;
    description.MiscFlags = 0;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    check_hr(d3d.d3d()->CreateTexture2D(&description, nullptr, &staging),
             "CreateTexture2D(staging)");

    const auto guard = d3d.lock();
    d3d.context()->CopyResource(staging.Get(), source.resource());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check_hr(d3d.context()->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped),
             "ID3D11DeviceContext::Map(staging)");
    const std::size_t row_bytes =
        static_cast<std::size_t>(description.Width) * rhi::texture_format_bytes(texture.format());
    std::vector<std::uint8_t> out(row_bytes * description.Height);
    for (UINT row = 0; row < description.Height; ++row) {
        std::memcpy(out.data() + row * row_bytes,
                    static_cast<const std::uint8_t*>(mapped.pData) + row * mapped.RowPitch,
                    row_bytes);
    }
    d3d.context()->Unmap(staging.Get(), 0);
    return out;
}

} // namespace tessera::rendering::d3d11
