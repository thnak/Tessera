// SPDX-License-Identifier: MIT
//
// Private to src/: the one place Direct3D and DXGI types are allowed in a header.

#pragma once

#include "tessera/rendering/d3d11/d3d11_device.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/texture_region.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <d3d11_1.h>
#include <dxgi1_6.h>
#include <memory>
#include <mutex>
#include <vector>
#include <wrl/client.h>

namespace tessera::rendering::d3d11 {

namespace rhi = tessera::rendering::rhi;
using Microsoft::WRL::ComPtr;

[[noreturn]] void throw_hr(HRESULT result, const char* what);

inline void check_hr(HRESULT result, const char* what) {
    if (FAILED(result)) {
        throw_hr(result, what);
    }
}

// The DXGI format of an RHI color format; UNKNOWN for Depth32Float (a later slice).
[[nodiscard]] DXGI_FORMAT dxgi_format(rhi::TextureFormat format);

// The device the resources share. The immediate context is not thread safe, so every use takes
// `lock()`; the RHI contract is single-threaded per device, and this guards the destructor paths
// that can run on another thread.
class D3d11Pipeline;

class D3d11Device final : public rhi::Device {
public:
    D3d11Device(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context,
                ComPtr<IDXGIAdapter1> adapter, bool software, bool debug_layer);
    ~D3d11Device() override;

    [[nodiscard]] rhi::Backend backend() const override {
        return rhi::Backend::D3D11;
    }
    [[nodiscard]] rhi::RhiCapabilities capabilities() const override;
    std::unique_ptr<rhi::Buffer> create_buffer(const rhi::BufferDesc& desc) override;
    std::unique_ptr<rhi::Texture> create_texture(const rhi::TextureDesc& desc) override;
    std::unique_ptr<rhi::Pipeline> create_pipeline(const rhi::PipelineDesc& desc) override;
    std::unique_ptr<rhi::RenderTarget>
    create_render_target(const rhi::RenderTargetDesc& desc) override;
    std::unique_ptr<rhi::CommandList> create_command_list() override;
    [[nodiscard]] std::expected<std::unique_ptr<rhi::Swapchain>, rhi::SwapchainError>
    create_swapchain(const rhi::SwapchainDesc& desc) override;
    void wait_idle() override;
    [[nodiscard]] bool supports_sample_count(rhi::TextureFormat format,
                                             std::uint32_t count) const override;
    // D3D11 blends per channel with SRC1 factors; the capability follows the LCD text program
    // (batched2d_lcd) being in the DXBC table, since a pipeline needs both.
    [[nodiscard]] bool supports_dual_source_blend() const override;
    // GenerateMips covers every color format this RHI exposes (feature level 11_0).
    [[nodiscard]] bool supports_texture_mipmaps(rhi::TextureFormat format) const override {
        return format != rhi::TextureFormat::Depth32Float;
    }
    // A Storage buffer is a raw shader-resource view read by a ByteAddressBuffer (feature level
    // 11_0); the clip-record and gradient paths of batched2d use it.
    [[nodiscard]] bool supports_storage_buffers() const override {
        return true;
    }
    // copy_buffer_to_texture is a region upload from the buffer's bytes (ADR-072).
    [[nodiscard]] bool supports_buffer_texture_copy() const override {
        return true;
    }
    [[nodiscard]] rhi::DeviceStatus status() const override;
    // True (and the device marked lost) when the GPU reports a removed or reset device.
    [[nodiscard]] bool check_lost() const;
    [[nodiscard]] rhi::DeviceIdentity device_identity() const override;

    // The DXGI factory that made this device's adapter (swapchains come from it).
    [[nodiscard]] ComPtr<IDXGIFactory2> factory() const;
    [[nodiscard]] bool tearing_supported() const;
    [[nodiscard]] ID3D11Device* d3d() const {
        return device_.Get();
    }
    [[nodiscard]] ID3D11DeviceContext* context() const {
        return context_.Get();
    }
    [[nodiscard]] std::unique_lock<std::mutex> lock() {
        return std::unique_lock<std::mutex>(mutex_);
    }
    [[nodiscard]] bool software() const {
        return software_;
    }
    // Live-byte accounting by purpose (RHI 1.14); resources call this when they are created and
    // destroyed. Lock-free: destructors may run on any thread.
    void account(rhi::MemoryCategory category, std::int64_t delta);
    [[nodiscard]] rhi::DeviceMemoryStats memory_statistics() const override;
    // The GPU-timestamp probe: queries are supported and the period is the one the driver reports
    // for a disjoint query. Probed once, on first use.
    [[nodiscard]] rhi::GpuTimestampCapability timestamp_capability() const override;
    // The backend's own scaled-copy program and the clamped sampler for `filter` (blit_target).
    // Created on first use; throws when the build has no DXBC for the blit.
    [[nodiscard]] D3d11Pipeline& blit_pipeline();
    [[nodiscard]] ID3D11SamplerState* blit_sampler(rhi::Filter filter);
    // Prints the debug layer's queued messages to stderr; a no-op without the layer.
    void drain_debug_messages();

private:
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<IDXGIAdapter1> adapter_;
    ComPtr<ID3D11InfoQueue> info_queue_;
    struct CategoryCounter {
        std::atomic<std::uint64_t> live{0};
        std::atomic<std::uint64_t> peak{0};
    };
    std::array<CategoryCounter, rhi::kMemoryCategoryCount> categories_{};
    mutable rhi::GpuTimestampCapability timestamp_capability_{};
    mutable bool timestamps_probed_ = false;
    std::unique_ptr<D3d11Pipeline> blit_pipeline_;
    ComPtr<ID3D11SamplerState> blit_samplers_[2];
    std::mutex mutex_;
    bool software_ = false;
};

} // namespace tessera::rendering::d3d11
