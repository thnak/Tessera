// SPDX-License-Identifier: MIT
//
// Buffer, texture, render target and pipeline objects of the D3D12 backend.

#pragma once

#include "d3d12_internal.hpp"
#include "tessera/rendering/rhi/external_fence_edges.hpp"

namespace tessera::rendering::d3d12 {

[[nodiscard]] DXGI_FORMAT dxgi_format(rhi::TextureFormat format);

// Default-heap texture resource, a small barrier helper shared by every transition.
void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource,
                D3D12_RESOURCE_STATES& tracked, D3D12_RESOURCE_STATES next);

class D3d12Buffer final : public rhi::Buffer {
public:
    D3d12Buffer(D3d12Device& device, const rhi::BufferDesc& desc);
    ~D3d12Buffer() override;

    [[nodiscard]] std::size_t size() const override {
        return size_;
    }
    void write(const void* data, std::size_t size, std::size_t offset) override;
    void read(void* data, std::size_t size, std::size_t offset) const override;

    [[nodiscard]] ID3D12Resource* resource() const {
        return resource_.Get();
    }
    [[nodiscard]] rhi::BufferUsage usage() const {
        return usage_;
    }

private:
    D3d12Device& device_;
    ComPtr<ID3D12Resource> resource_;
    std::size_t size_;
    rhi::BufferUsage usage_;
    std::uint8_t* mapped_ = nullptr;
};

class D3d12Texture final : public rhi::Texture {
public:
    D3d12Texture(D3d12Device& device, const rhi::TextureDesc& desc);
    ~D3d12Texture() override;

    [[nodiscard]] rhi::Extent2D extent() const override {
        return extent_;
    }
    [[nodiscard]] rhi::TextureFormat format() const override {
        return format_;
    }
    [[nodiscard]] std::uint32_t sample_count() const override {
        return samples_;
    }
    void write(const void* data, std::size_t size) override;
    void write_region(const rhi::TextureRegion& region, const void* data,
                      std::size_t row_pitch) override;

    [[nodiscard]] ID3D12Resource* resource() const {
        return resource_.Get();
    }
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE srv() const {
        return srv_;
    }
    [[nodiscard]] rhi::Filter filter() const {
        return filter_;
    }
    [[nodiscard]] rhi::AddressMode address() const {
        return address_;
    }

private:
    D3d12Device& device_;
    ComPtr<ID3D12Resource> resource_;
    rhi::Extent2D extent_;
    rhi::TextureFormat format_;
    std::uint32_t samples_;
    rhi::Filter filter_;
    rhi::AddressMode address_;
    rhi::MemoryCategory category_;
    std::int64_t bytes_ = 0;
    D3D12_CPU_DESCRIPTOR_HANDLE srv_{};
    bool has_srv_ = false;
};

// Copies a tightly or loosely packed image region into a texture that rests in the sampled state,
// through an upload buffer, on the device's one-shot upload list.
void upload_texture_region(D3d12Device& device, ID3D12Resource* texture, rhi::TextureFormat format,
                           const rhi::TextureRegion& region, const void* data,
                           std::size_t row_pitch);

class D3d12RenderTarget final : public rhi::RenderTarget {
public:
    D3d12RenderTarget(D3d12Device& device, const rhi::RenderTargetDesc& desc);
    // A swapchain image: borrowed from DXGI, presentable, resting in PRESENT.
    D3d12RenderTarget(D3d12Device& device, ComPtr<ID3D12Resource> image, rhi::Extent2D extent,
                      rhi::TextureFormat format);
    ~D3d12RenderTarget() override;

    [[nodiscard]] rhi::Extent2D extent() const override {
        return extent_;
    }
    [[nodiscard]] rhi::TextureFormat format() const override {
        return format_;
    }
    [[nodiscard]] std::uint32_t sample_count() const override {
        return samples_;
    }
    [[nodiscard]] bool presentable() const override {
        return presentable_;
    }
    [[nodiscard]] rhi::Filter filter() const override {
        return filter_;
    }
    [[nodiscard]] rhi::AddressMode address() const override {
        return address_;
    }

    // The image a pass renders into (the multisample image for a 4x target).
    [[nodiscard]] ID3D12Resource* render_resource() const {
        return msaa_.Get() != nullptr ? msaa_.Get() : image_.Get();
    }
    // The 1-sample image copies, samples and readback observe.
    [[nodiscard]] ID3D12Resource* image() const {
        return image_.Get();
    }
    [[nodiscard]] ID3D12Resource* msaa() const {
        return msaa_.Get();
    }
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE rtv() const {
        return rtv_;
    }
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE srv() const {
        return srv_;
    }

    // Bookkeeping the command list updates while it records (the target itself is const there).
    mutable D3D12_RESOURCE_STATES image_state;
    mutable D3D12_RESOURCE_STATES msaa_state = D3D12_RESOURCE_STATE_RENDER_TARGET;
    mutable bool has_content = false;

private:
    void create_views();

    D3d12Device& device_;
    ComPtr<ID3D12Resource> image_;
    ComPtr<ID3D12Resource> msaa_;
    rhi::Extent2D extent_;
    rhi::TextureFormat format_;
    std::uint32_t samples_ = 1;
    rhi::Filter filter_ = rhi::Filter::Linear;
    rhi::AddressMode address_ = rhi::AddressMode::ClampToEdge;
    bool presentable_ = false;
    std::int64_t bytes_ = 0;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv_{};
    D3D12_CPU_DESCRIPTOR_HANDLE srv_{};
};

// An imported external texture (RHI 1.35, issue #1302): the D3D12 resource opened from the
// producer's shared NT handle, one SRV for BGRA/RGBA or two plane SRVs for NV12, and the imported
// shared fence. The acquire/release handshake is queue-side (ID3D12CommandQueue::Wait/Signal around
// the submission that uses the texture), so it never blocks the CPU.
class D3d12ExternalTexture final : public rhi::ExternalTexture {
public:
    D3d12ExternalTexture(D3d12Device& device, rhi::ExternalTextureDesc desc,
                         ComPtr<ID3D12Resource> resource,
                         std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 2> srvs, std::uint32_t srv_count,
                         ComPtr<ID3D12Fence> fence);
    ~D3d12ExternalTexture() override;

    [[nodiscard]] rhi::Extent2D extent() const override {
        return desc_.extent;
    }
    [[nodiscard]] rhi::ExternalTextureFormat format() const override {
        return desc_.format;
    }
    [[nodiscard]] rhi::YuvColorInfo color() const override {
        return desc_.color;
    }
    void acquire(std::uint64_t producer_value) override;
    [[nodiscard]] std::uint64_t release() override;

    // The SRVs `bind_external_texture` copies into the shader-visible ring: the colour or luma
    // view, and the NV12 chroma view.
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE srv() const {
        return srvs_[0];
    }
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE chroma_srv() const {
        return srvs_[1];
    }
    [[nodiscard]] ID3D12Fence* fence() const {
        return fence_.Get();
    }

    // The edges queued since the last submission that used the texture; taking them clears them.
    [[nodiscard]] rhi::ExternalFenceEdges::Pending take_edges() const {
        return edges_.take();
    }

private:
    D3d12Device& device_;
    rhi::ExternalTextureDesc desc_;
    ComPtr<ID3D12Resource> resource_;
    std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 2> srvs_{};
    std::uint32_t srv_count_ = 0;
    ComPtr<ID3D12Fence> fence_;
    // Consumed by a command list, which holds the texture const like every other bound resource.
    mutable rhi::ExternalFenceEdges edges_;
};

class D3d12Pipeline final : public rhi::Pipeline {
public:
    D3d12Pipeline(D3d12Device& device, const rhi::PipelineDesc& desc);

    [[nodiscard]] std::uint32_t sample_count() const override {
        return samples_;
    }
    [[nodiscard]] bool declares_storage_buffer() const override {
        return storage_declared_;
    }
    [[nodiscard]] bool samples_nv12() const override {
        return nv12_;
    }
    // The program reads the record buffer, whether or not the caller declared it.
    [[nodiscard]] bool needs_storage() const {
        return storage_;
    }

    [[nodiscard]] ID3D12PipelineState* state() const {
        return state_.Get();
    }
    [[nodiscard]] ID3D12RootSignature* root() const {
        return root_.Get();
    }
    [[nodiscard]] std::uint32_t stride() const {
        return stride_;
    }
    [[nodiscard]] std::uint32_t push_constant_size() const {
        return push_size_;
    }
    [[nodiscard]] bool uses_texture() const {
        return texture_;
    }
    // Root parameter indices; kNoRoot where the signature has no such parameter.
    static constexpr UINT kNoRoot = 0xFFFFFFFFu;
    UINT constants_index = kNoRoot;
    UINT texture_index = kNoRoot;
    UINT sampler_index = kNoRoot;
    UINT chroma_index = kNoRoot;
    UINT storage_index = kNoRoot;

private:
    ComPtr<ID3D12RootSignature> root_;
    ComPtr<ID3D12PipelineState> state_;
    std::uint32_t samples_;
    std::uint32_t stride_;
    std::uint32_t push_size_;
    bool texture_;
    bool storage_;
    bool storage_declared_;
    bool nv12_;
};

} // namespace tessera::rendering::d3d12
