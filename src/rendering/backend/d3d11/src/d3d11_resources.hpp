// SPDX-License-Identifier: MIT

#pragma once

#include "d3d11_internal.hpp"

namespace tessera::rendering::d3d11 {

// A buffer. Staging and Readback buffers are STAGING (CPU mapped, never bound). Vertex, index,
// uniform and storage buffers are DEFAULT GPU buffers plus a CPU shadow: D3D11 cannot bind a
// STAGING resource and cannot read a DEFAULT one back, and the RHI's Buffer contract needs `read`.
class D3d11Buffer final : public rhi::Buffer {
public:
    D3d11Buffer(D3d11Device& device, const rhi::BufferDesc& desc);
    ~D3d11Buffer() override;

    [[nodiscard]] std::size_t size() const override {
        return size_;
    }
    void write(const void* data, std::size_t size, std::size_t offset) override;
    void read(void* data, std::size_t size, std::size_t offset) const override;

    [[nodiscard]] ID3D11Buffer* gpu() const {
        return buffer_.Get();
    }
    // The raw shader-resource view of a Storage buffer (a ByteAddressBuffer in the shader).
    [[nodiscard]] ID3D11ShaderResourceView* srv() const {
        return srv_.Get();
    }
    [[nodiscard]] rhi::BufferUsage usage() const {
        return usage_;
    }

private:
    D3d11Device& device_;
    ComPtr<ID3D11Buffer> buffer_;
    ComPtr<ID3D11ShaderResourceView> srv_;
    std::vector<std::uint8_t> shadow_; // empty for STAGING buffers
    std::size_t size_ = 0;
    rhi::BufferUsage usage_ = rhi::BufferUsage::Vertex;
};

// The sampler a texture or target is read with, fixed at creation (RHI 1.3).
[[nodiscard]] ComPtr<ID3D11SamplerState> make_sampler(D3d11Device& device, rhi::Filter filter,
                                                      rhi::AddressMode address);

class D3d11Texture final : public rhi::Texture {
public:
    D3d11Texture(D3d11Device& device, const rhi::TextureDesc& desc);
    ~D3d11Texture() override;

    [[nodiscard]] rhi::Extent2D extent() const override {
        return extent_;
    }
    [[nodiscard]] rhi::TextureFormat format() const override {
        return format_;
    }
    [[nodiscard]] std::uint32_t sample_count() const override {
        return samples_;
    }
    [[nodiscard]] std::uint32_t levels() const override {
        return levels_;
    }
    void write(const void* data, std::size_t size) override;
    void write_region(const rhi::TextureRegion& region, const void* data,
                      std::size_t row_pitch) override;

    [[nodiscard]] ID3D11Texture2D* resource() const {
        return texture_.Get();
    }
    [[nodiscard]] ID3D11ShaderResourceView* srv() const {
        return srv_.Get();
    }
    [[nodiscard]] ID3D11SamplerState* sampler() const {
        return sampler_.Get();
    }

private:
    D3d11Device& device_;
    ComPtr<ID3D11Texture2D> texture_;
    ComPtr<ID3D11ShaderResourceView> srv_;
    ComPtr<ID3D11SamplerState> sampler_;
    rhi::Extent2D extent_;
    rhi::TextureFormat format_ = rhi::TextureFormat::R8G8B8A8Unorm;
    std::uint32_t samples_ = 1;
    std::uint32_t levels_ = 1;
    rhi::MemoryCategory category_ = rhi::MemoryCategory::Other;
    std::int64_t bytes_ = 0;
};

} // namespace tessera::rendering::d3d11
