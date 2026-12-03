// SPDX-License-Identifier: MIT

#include "d3d12_swapchain.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace tessera::rendering::d3d12 {
namespace {

DXGI_FORMAT swapchain_format(rhi::TextureFormat format) {
    // Flip-model swapchains take the UNORM formats only; RHI 1.13 presents UNORM anyway.
    switch (format) {
    case rhi::TextureFormat::R8G8B8A8Unorm:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case rhi::TextureFormat::B8G8R8A8Unorm:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    default:
        return DXGI_FORMAT_UNKNOWN;
    }
}

bool verbose() {
    static const bool on = GetEnvironmentVariableA("TESSERA_D3D12_VERBOSE", nullptr, 0) != 0;
    return on;
}

class D3d12Swapchain final : public rhi::Swapchain {
public:
    D3d12Swapchain(D3d12Device& device, ComPtr<IDXGISwapChain3> chain,
                   const rhi::SwapchainDesc& desc, UINT flags, HANDLE waitable)
        : device_(device),
          chain_(std::move(chain)),
          format_(desc.format),
          count_(desc.image_count),
          vsync_(desc.vsync),
          flags_(flags),
          waitable_(waitable),
          extent_(desc.extent),
          pending_(desc.extent) {
        acquired_.assign(count_, false);
        create_targets();
    }

    ~D3d12Swapchain() override {
        // The images are about to go away: nothing queued may still draw into them.
        device_.wait_for(device_.last_submitted(), 5000);
        targets_.clear();
        if (waitable_ != nullptr) {
            CloseHandle(waitable_);
        }
    }

    [[nodiscard]] rhi::Extent2D extent() const override {
        return extent_;
    }
    [[nodiscard]] rhi::TextureFormat format() const override {
        return format_;
    }
    [[nodiscard]] std::uint32_t image_count() const override {
        return count_;
    }
    [[nodiscard]] bool supports_copy_present() const override {
        return true;
    }
    [[nodiscard]] bool supports_present_readback() const override {
        return true;
    }

    [[nodiscard]] std::expected<std::uint32_t, rhi::SwapchainError>
    acquire_next_image(std::uint64_t timeout_ms) override {
        if (device_.check_lost()) {
            return std::unexpected(rhi::SwapchainError::DeviceLost);
        }
        if (pending_.width != extent_.width || pending_.height != extent_.height) {
            return recreate();
        }
        if (!waited_) {
            // The waitable object is signalled when the compositor has room for another frame; it
            // is what keeps the UI thread from queueing frames the screen cannot show.
            const DWORD ms = static_cast<DWORD>(std::min<std::uint64_t>(timeout_ms, 100));
            const auto w0 = std::chrono::steady_clock::now();
            const bool timed_out = waitable_ != nullptr &&
                                   WaitForSingleObjectEx(waitable_, ms, FALSE) != WAIT_OBJECT_0;
            if (verbose()) {
                const auto w1 = std::chrono::steady_clock::now();
                std::fprintf(stderr, "d3d12: acquire gap %.1f ms, wait %.1f ms\n",
                             std::chrono::duration<double, std::milli>(w0 - last_acquire_).count(),
                             std::chrono::duration<double, std::milli>(w1 - w0).count());
                last_acquire_ = w1;
            }
            if (timed_out) {
                return std::unexpected(rhi::SwapchainError::Timeout);
            }
            waited_ = true;
        }
        const std::uint32_t index = chain_->GetCurrentBackBufferIndex();
        acquired_[index] = true;
        return index;
    }

    [[nodiscard]] std::expected<void, rhi::SwapchainError> present(std::uint32_t image) override {
        if (image >= count_ || !acquired_[image]) {
            return std::unexpected(rhi::SwapchainError::OutOfDate);
        }
        const bool tearing = !vsync_ && (flags_ & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) != 0;
        const auto p0 = std::chrono::steady_clock::now();
        const HRESULT result =
            chain_->Present(vsync_ ? 1 : 0, tearing ? DXGI_PRESENT_ALLOW_TEARING : 0);
        if (verbose()) {
            std::fprintf(
                stderr, "d3d12: present %.1f ms (since acquire %.1f ms)\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - p0)
                    .count(),
                std::chrono::duration<double, std::milli>(p0 - last_acquire_).count());
        }
        std::fill(acquired_.begin(), acquired_.end(), false);
        waited_ = false;
        if (result == DXGI_ERROR_DEVICE_REMOVED || result == DXGI_ERROR_DEVICE_RESET) {
            device_.check_lost();
            return std::unexpected(rhi::SwapchainError::DeviceLost);
        }
        if (FAILED(result)) {
            return std::unexpected(rhi::SwapchainError::SurfaceLost);
        }
        return {};
    }

    void resize(rhi::Extent2D extent) override {
        pending_ = {std::max(extent.width, 1U), std::max(extent.height, 1U)};
    }

    [[nodiscard]] rhi::RenderTarget* image_target(std::uint32_t index) override {
        return index < targets_.size() ? targets_[index].get() : nullptr;
    }

private:
    void create_targets() {
        targets_.clear();
        for (std::uint32_t index = 0; index < count_; ++index) {
            ComPtr<ID3D12Resource> image;
            check_hr(chain_->GetBuffer(index, IID_PPV_ARGS(&image)), "IDXGISwapChain::GetBuffer");
            targets_.push_back(
                std::make_unique<D3d12RenderTarget>(device_, std::move(image), extent_, format_));
        }
    }

    // ResizeBuffers needs every reference to the images gone, so the queue drains first (the one
    // place this backend waits on the GPU outside teardown) and the next acquire reports OutOfDate
    // with the pending extent adopted, as the RHI contract says.
    std::expected<std::uint32_t, rhi::SwapchainError> recreate() {
        const auto t0 = std::chrono::steady_clock::now();
        device_.wait_for(device_.last_submitted(), 2000);
        device_.reap();
        targets_.clear();
        const auto t1 = std::chrono::steady_clock::now();
        const HRESULT result = chain_->ResizeBuffers(count_, pending_.width, pending_.height,
                                                     DXGI_FORMAT_UNKNOWN, flags_);
        if (verbose()) {
            const auto t2 = std::chrono::steady_clock::now();
            const auto ms = [](auto a, auto b) {
                return std::chrono::duration<double, std::milli>(b - a).count();
            };
            std::fprintf(stderr,
                         "d3d12: ResizeBuffers %ux%u -> 0x%08lX (idle %.1f ms, resize %.1f ms)\n",
                         pending_.width, pending_.height, static_cast<unsigned long>(result),
                         ms(t0, t1), ms(t1, t2));
        }
        if (FAILED(result)) {
            device_.check_lost();
            return std::unexpected(result == DXGI_ERROR_DEVICE_REMOVED
                                       ? rhi::SwapchainError::DeviceLost
                                       : rhi::SwapchainError::SurfaceLost);
        }
        extent_ = pending_;
        std::fill(acquired_.begin(), acquired_.end(), false);
        waited_ = false;
        create_targets();
        return std::unexpected(rhi::SwapchainError::OutOfDate);
    }

    D3d12Device& device_;
    ComPtr<IDXGISwapChain3> chain_;
    rhi::TextureFormat format_;
    std::uint32_t count_;
    bool vsync_;
    UINT flags_;
    HANDLE waitable_;
    rhi::Extent2D extent_;
    rhi::Extent2D pending_;
    bool waited_ = false;
    std::chrono::steady_clock::time_point last_acquire_{};
    std::vector<bool> acquired_;
    std::vector<std::unique_ptr<D3d12RenderTarget>> targets_;
};

} // namespace

std::expected<std::unique_ptr<rhi::Swapchain>, rhi::SwapchainError>
create_d3d12_swapchain(D3d12Device& device, const rhi::SwapchainDesc& desc) {
    const DXGI_FORMAT format = swapchain_format(desc.format);
    if (desc.image_count < 2 || desc.native_window == nullptr || format == DXGI_FORMAT_UNKNOWN ||
        desc.extent.width == 0 || desc.extent.height == 0) {
        return std::unexpected(rhi::SwapchainError::NotSupported);
    }
    // A translucent window needs a composition swapchain; until that path exists the request is
    // honoured as opaque, and Swapchain::alpha_mode() tells the caller.
    DXGI_SWAP_CHAIN_DESC1 description{};
    description.Width = desc.extent.width;
    description.Height = desc.extent.height;
    description.Format = format;
    description.SampleDesc.Count = 1;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.BufferCount = desc.image_count;
    // NONE keeps the previous frame 1:1 from the top-left while a resize is pending (the uncovered
    // part is empty, like the Vulkan backend) instead of stretching it, which squashed text.
    description.Scaling = DXGI_SCALING_NONE;
    description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    description.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    description.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    if (device.tearing_supported()) {
        description.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    }

    const auto window = static_cast<HWND>(desc.native_window);
    ComPtr<IDXGISwapChain1> chain1;
    const HRESULT created = device.factory()->CreateSwapChainForHwnd(
        device.queue(), window, &description, nullptr, nullptr, &chain1);
    if (FAILED(created)) {
        return std::unexpected(created == DXGI_ERROR_DEVICE_REMOVED
                                   ? rhi::SwapchainError::DeviceLost
                                   : rhi::SwapchainError::SurfaceLost);
    }
    device.factory()->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
    ComPtr<IDXGISwapChain3> chain;
    if (FAILED(chain1.As(&chain))) {
        return std::unexpected(rhi::SwapchainError::NotSupported);
    }
    HANDLE waitable = nullptr;
    // One frame ahead of the screen with two images, two with more: the lowest latency that still
    // lets the CPU record while the GPU draws.
    chain->SetMaximumFrameLatency(std::max(1U, std::min(desc.image_count - 1U, 3U)));
    waitable = chain->GetFrameLatencyWaitableObject();
    try {
        return std::unique_ptr<rhi::Swapchain>(std::make_unique<D3d12Swapchain>(
            device, std::move(chain), desc, description.Flags, waitable));
    } catch (const std::exception&) {
        // Creation reports errors as values (rhi.md): a failed GetBuffer is a lost surface.
        return std::unexpected(rhi::SwapchainError::SurfaceLost);
    }
}

} // namespace tessera::rendering::d3d12
