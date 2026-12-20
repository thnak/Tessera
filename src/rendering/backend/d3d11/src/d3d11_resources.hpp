// SPDX-License-Identifier: MIT

#pragma once

#include "d3d11_internal.hpp"

namespace tessera::rendering::d3d11 {

// A host-visible buffer. Slice 1 has nothing that binds it to the pipeline, so every usage is a
// STAGING buffer the CPU maps for both write and read (what the RHI's Buffer contract needs); the
// slice that adds draws gives vertex/index/uniform/storage buffers a GPU-side twin.
class D3d11Buffer final : public rhi::Buffer {
public:
    D3d11Buffer(D3d11Device& device, const rhi::BufferDesc& desc);

    [[nodiscard]] std::size_t size() const override {
        return size_;
    }
    void write(const void* data, std::size_t size, std::size_t offset) override;
    void read(void* data, std::size_t size, std::size_t offset) const override;

private:
    D3d11Device& device_;
    ComPtr<ID3D11Buffer> buffer_;
    std::size_t size_ = 0;
};

class D3d11Texture final : public rhi::Texture {
public:
    D3d11Texture(D3d11Device& device, const rhi::TextureDesc& desc);

    [[nodiscard]] rhi::Extent2D extent() const override {
        return extent_;
    }
    [[nodiscard]] rhi::TextureFormat format() const override {
        return format_;
    }
    void write(const void* data, std::size_t size) override;
    void write_region(const rhi::TextureRegion& region, const void* data,
                      std::size_t row_pitch) override;

    [[nodiscard]] ID3D11Texture2D* resource() const {
        return texture_.Get();
    }

private:
    D3d11Device& device_;
    ComPtr<ID3D11Texture2D> texture_;
    rhi::Extent2D extent_;
    rhi::TextureFormat format_ = rhi::TextureFormat::R8G8B8A8Unorm;
};

} // namespace tessera::rendering::d3d11
