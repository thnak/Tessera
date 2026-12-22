// SPDX-License-Identifier: MIT
//
// Private to src/: the one place Direct3D and DXGI types are allowed in a header.

#pragma once

#include "tessera/rendering/d3d12/d3d12_device.hpp"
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
#include <d3d12.h>
#include <deque>
#include <dxgi1_6.h>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>
#include <wrl/client.h>

namespace tessera::rendering::d3d12 {

// The shader-visible SRV ring: one slot per bind_texture / bind_sampled_target.
inline constexpr std::uint64_t kRingCapacity = 8192;

namespace rhi = tessera::rendering::rhi;
using Microsoft::WRL::ComPtr;

[[noreturn]] void throw_hr(HRESULT result, const char* what);

inline void check_hr(HRESULT result, const char* what) {
    if (FAILED(result)) {
        throw_hr(result, what);
    }
}

// The state a sampled, copy-source render target rests in between passes. D3D12 lets read states
// combine, so one resting state covers both uses and a copy or a sampled bind needs no barrier.
inline constexpr D3D12_RESOURCE_STATES kReadable =
    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_COPY_SOURCE;

// An adapter LUID as one integer, the form `ExternalTextureCaps::adapter_luid` documents.
[[nodiscard]] inline std::uint64_t luid_value(const LUID& luid) {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(luid.HighPart)) << 32U) |
           luid.LowPart;
}

// Maximum bytes of root constants a pipeline may declare (32 dwords).
inline constexpr std::uint32_t kMaxPushConstantBytes = 128;

// A CPU-visible (non-shader-visible) descriptor allocator over growing heaps with a free list.
class DescriptorPool {
public:
    DescriptorPool(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type);
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE allocate();
    void release(D3D12_CPU_DESCRIPTOR_HANDLE handle);

private:
    ID3D12Device* device_;
    D3D12_DESCRIPTOR_HEAP_TYPE type_;
    UINT increment_;
    std::vector<ComPtr<ID3D12DescriptorHeap>> heaps_;
    std::vector<SIZE_T> free_;
    std::mutex mutex_;
};

struct CategoryCounter {
    std::atomic<std::uint64_t> live{0};
    std::atomic<std::uint64_t> peak{0};
};

class D3d12Device final : public rhi::Device {
public:
    D3d12Device(ComPtr<IDXGIFactory6> factory, ComPtr<IDXGIAdapter1> adapter,
                ComPtr<ID3D12Device> device, bool software_adapter);
    ~D3d12Device() override;

    [[nodiscard]] rhi::Backend backend() const override;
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
    [[nodiscard]] rhi::DeviceMemoryStats memory_statistics() const override;
    [[nodiscard]] bool supports_sample_count(rhi::TextureFormat format,
                                             std::uint32_t sample_count) const override;
    [[nodiscard]] bool supports_dual_source_blend() const override;
    [[nodiscard]] bool supports_texture_mipmaps(rhi::TextureFormat format) const override;
    [[nodiscard]] bool supports_storage_buffers() const override;
    // RHI 1.35 (issue #1302): shared NT handles a real adapter can open. A WARP device reports
    // nothing, the issue's WARP acceptance run; import then answers Unsupported instead of failing
    // inside OpenSharedHandle.
    [[nodiscard]] rhi::ExternalTextureCaps external_texture_caps() const override;
    std::expected<std::unique_ptr<rhi::ExternalTexture>, rhi::ExternalTextureError>
    import_external_texture(const rhi::ExternalTextureDesc& desc) override;
    [[nodiscard]] rhi::DeviceStatus status() const override;
    [[nodiscard]] rhi::DeviceIdentity device_identity() const override;
    bool load_pipeline_cache(std::span<const std::uint8_t> data) override;
    [[nodiscard]] std::vector<std::uint8_t> pipeline_cache_data() const override;

    // --- Shared with the resource classes (not part of the RHI) ---------------------------------
    [[nodiscard]] ID3D12PipelineLibrary* pipeline_library() const {
        return pipeline_library_.Get();
    }
    void initialize_pipeline_library();
    [[nodiscard]] ID3D12Device* d3d() const {
        return device_.Get();
    }
    [[nodiscard]] IDXGIFactory6* factory() const {
        return factory_.Get();
    }
    [[nodiscard]] ID3D12CommandQueue* queue() const {
        return queue_.Get();
    }
    [[nodiscard]] bool tearing_supported() const {
        return tearing_;
    }
    [[nodiscard]] bool lost() const {
        return lost_.load();
    }
    // Checks GetDeviceRemovedReason and records the loss; returns true when the device is lost.
    bool check_lost();

    [[nodiscard]] DescriptorPool& cpu_srv_pool() {
        return srv_pool_;
    }
    [[nodiscard]] DescriptorPool& cpu_rtv_pool() {
        return rtv_pool_;
    }

    // Submits one closed list on the direct queue and signals the fence. Returns the fence value
    // that is reached when the GPU has finished it.
    std::uint64_t execute(ID3D12CommandList* list);
    [[nodiscard]] bool is_reached(std::uint64_t value) const;
    // Waits at most timeout_ms (INFINITE allowed); true when the value was reached.
    bool wait_for(std::uint64_t value, std::uint64_t timeout_ms);
    [[nodiscard]] std::uint64_t last_submitted() const {
        return submitted_.load();
    }

    // Keeps an object alive until every submission made so far has finished, then releases it.
    void retire(ComPtr<IUnknown> object);
    void reap();

    // Records into a one-shot list, submits it, and keeps keep_alive until it finished. The queue
    // executes in order, so later frames see the upload.
    void submit_upload(const std::function<void(ID3D12GraphicsCommandList*)>& record,
                       std::vector<ComPtr<IUnknown>> keep_alive);

    // One slot of the shader-visible SRV ring, with the source descriptor copied into it.
    [[nodiscard]] D3D12_GPU_DESCRIPTOR_HANDLE allocate_srv(D3D12_CPU_DESCRIPTOR_HANDLE source);
    [[nodiscard]] D3D12_GPU_DESCRIPTOR_HANDLE sampler(rhi::Filter filter,
                                                      rhi::AddressMode address) const;
    [[nodiscard]] ID3D12DescriptorHeap* srv_heap() const {
        return srv_heap_.Get();
    }
    [[nodiscard]] ID3D12DescriptorHeap* sampler_heap() const {
        return sampler_heap_.Get();
    }

    [[nodiscard]] ComPtr<ID3D12RootSignature>
    root_signature(std::uint32_t push_constant_bytes, bool texture, bool storage, bool chroma);

    void account(rhi::MemoryCategory category, std::int64_t delta);

private:
    ComPtr<IDXGIFactory6> factory_;
    ComPtr<IDXGIAdapter1> adapter_;
    ComPtr<ID3D12Device> device_;
    ComPtr<ID3D12CommandQueue> queue_;
    ComPtr<ID3D12Fence> fence_;
    HANDLE fence_event_ = nullptr;
    std::atomic<std::uint64_t> submitted_{0};
    std::atomic<bool> lost_{false};
    bool tearing_ = false;
    bool software_ = false;

    DescriptorPool rtv_pool_;
    DescriptorPool srv_pool_;
    ComPtr<ID3D12DescriptorHeap> srv_heap_;
    ComPtr<ID3D12DescriptorHeap> sampler_heap_;
    UINT srv_increment_ = 0;
    UINT sampler_increment_ = 0;

    std::mutex mutex_;
    struct Retired {
        std::uint64_t value;
        ComPtr<IUnknown> object;
    };
    std::deque<Retired> retired_;

    // SRV ring: single-descriptor allocations, never reusing a slot a submission in flight or a
    // recorded-but-unsubmitted list may still read (see allocate_srv).
    std::uint64_t ring_head_ = 0;
    std::uint64_t ring_safe_ = 0;
    struct RingMark {
        std::uint64_t value;
        std::uint64_t head;
    };
    std::deque<RingMark> ring_marks_;

    std::map<std::uint32_t, ComPtr<ID3D12RootSignature>> root_signatures_;
    // RHI 1.30 (ADR-144): the driver pipeline library and the blob backing it. D3D12 keeps a
    // pointer to the input blob for the library's lifetime, so the bytes stay alive here.
    ComPtr<ID3D12PipelineLibrary> pipeline_library_;
    std::vector<std::uint8_t> pipeline_library_blob_;
    std::array<CategoryCounter, rhi::kMemoryCategoryCount> categories_;
};

} // namespace tessera::rendering::d3d12
