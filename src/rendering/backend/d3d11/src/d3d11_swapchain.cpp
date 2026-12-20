// SPDX-License-Identifier: MIT

#include "d3d11_shader_registry.hpp"
#include "d3d11_swapchain.hpp"
#include "d3d11_targets.hpp"

#include <algorithm>

namespace tessera::rendering::d3d11 {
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

// In D3D11 only buffer 0 is ever rendered to: the runtime rotates the buffers behind it at each
// Present. So there is one render target, and the acquire index only tracks "an image is out".
class D3d11Swapchain final : public rhi::Swapchain {
public:
    D3d11Swapchain(D3d11Device& device, ComPtr<IDXGISwapChain1> chain,
                   const rhi::SwapchainDesc& desc, UINT flags, bool flip)
        : device_(device),
          chain_(std::move(chain)),
          format_(desc.format),
          count_(flip ? desc.image_count : 1),
          vsync_(desc.vsync),
          flags_(flags),
          flip_(flip),
          extent_(desc.extent),
          pending_(desc.extent) {
        ComPtr<IDXGISwapChain2> chain2;
        if (flip_ && SUCCEEDED(chain_.As(&chain2))) {
            // One frame ahead of the screen with two images, two with more: the lowest latency that
            // still lets the CPU record while the GPU draws.
            chain2->SetMaximumFrameLatency(std::max(1U, std::min(count_ - 1U, 3U)));
            waitable_ = chain2->GetFrameLatencyWaitableObject();
        }
        create_target();
    }

    ~D3d11Swapchain() override {
        release_target();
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
    // A scaled present is a blit_target draw into the back buffer (shaders/blit.hlsl).
    [[nodiscard]] bool supports_scaled_present() const override {
        return find_dxbc_program("tessera_d3d11_blit") != nullptr;
    }
    // CopySubresourceRegion writes the back buffer, so a frame target can be copied into it.
    [[nodiscard]] bool supports_copy_present() const override {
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
        if (!acquired_ && waitable_ != nullptr) {
            // Signalled when the compositor has room for another frame; it keeps the UI thread
            // from queueing frames the screen cannot show.
            const DWORD ms = static_cast<DWORD>(std::min<std::uint64_t>(timeout_ms, 100));
            if (WaitForSingleObjectEx(waitable_, ms, FALSE) != WAIT_OBJECT_0) {
                return std::unexpected(rhi::SwapchainError::Timeout);
            }
        }
        acquired_ = true;
        return next_index_;
    }

    [[nodiscard]] std::expected<void, rhi::SwapchainError> present(std::uint32_t image) override {
        if (!acquired_ || image != next_index_) {
            return std::unexpected(rhi::SwapchainError::OutOfDate);
        }
        const bool tearing = !vsync_ && (flags_ & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) != 0;
        const HRESULT result =
            chain_->Present(vsync_ ? 1 : 0, tearing ? DXGI_PRESENT_ALLOW_TEARING : 0);
        acquired_ = false;
        next_index_ = (next_index_ + 1U) % count_;
        if (result == DXGI_ERROR_DEVICE_REMOVED || result == DXGI_ERROR_DEVICE_RESET) {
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
        return index < count_ ? target_.get() : nullptr;
    }

private:
    void create_target() {
        ComPtr<ID3D11Texture2D> image;
        check_hr(chain_->GetBuffer(0, IID_PPV_ARGS(&image)), "IDXGISwapChain::GetBuffer");
        target_ = std::make_unique<D3d11RenderTarget>(device_, std::move(image), extent_, format_);
    }

    // ResizeBuffers needs every reference to the back buffer gone: the target, and any view the
    // context still holds. The next acquire reports OutOfDate with the pending extent adopted, as
    // the RHI contract says.
    void release_target() {
        target_.reset();
        const auto guard = device_.lock();
        device_.context()->ClearState();
        device_.context()->Flush();
    }

    std::expected<std::uint32_t, rhi::SwapchainError> recreate() {
        release_target();
        const HRESULT result = chain_->ResizeBuffers(count_, pending_.width, pending_.height,
                                                     DXGI_FORMAT_UNKNOWN, flags_);
        if (FAILED(result)) {
            return std::unexpected(result == DXGI_ERROR_DEVICE_REMOVED
                                       ? rhi::SwapchainError::DeviceLost
                                       : rhi::SwapchainError::SurfaceLost);
        }
        extent_ = pending_;
        acquired_ = false;
        create_target();
        return std::unexpected(rhi::SwapchainError::OutOfDate);
    }

    D3d11Device& device_;
    ComPtr<IDXGISwapChain1> chain_;
    rhi::TextureFormat format_;
    std::uint32_t count_;
    bool vsync_;
    UINT flags_;
    bool flip_;
    HANDLE waitable_ = nullptr;
    rhi::Extent2D extent_;
    rhi::Extent2D pending_;
    bool acquired_ = false;
    std::uint32_t next_index_ = 0;
    std::unique_ptr<D3d11RenderTarget> target_;
};

} // namespace

std::expected<std::unique_ptr<rhi::Swapchain>, rhi::SwapchainError>
create_d3d11_swapchain(D3d11Device& device, const rhi::SwapchainDesc& desc) {
    const DXGI_FORMAT format = swapchain_format(desc.format);
    if (desc.image_count < 2 || desc.native_window == nullptr || format == DXGI_FORMAT_UNKNOWN ||
        desc.extent.width == 0 || desc.extent.height == 0) {
        return std::unexpected(rhi::SwapchainError::NotSupported);
    }
    const ComPtr<IDXGIFactory2> factory = device.factory();
    if (factory == nullptr) {
        return std::unexpected(rhi::SwapchainError::NotSupported);
    }
    // A translucent window needs a composition swapchain; until that exists the request is honoured
    // as opaque, and Swapchain::alpha_mode() (the default, Opaque) tells the caller.
    DXGI_SWAP_CHAIN_DESC1 description{};
    description.Width = desc.extent.width;
    description.Height = desc.extent.height;
    description.Format = format;
    description.SampleDesc.Count = 1;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.BufferCount = desc.image_count;
    description.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    // NONE keeps the previous frame 1:1 from the top-left while a resize is pending instead of
    // stretching it, like the Vulkan and D3D12 backends.
    description.Scaling = DXGI_SCALING_NONE;
    description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    description.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    if (device.tearing_supported()) {
        description.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    }

    const auto window = static_cast<HWND>(desc.native_window);
    ComPtr<IDXGISwapChain1> chain;
    bool flip = true;
    HRESULT created = factory->CreateSwapChainForHwnd(device.d3d(), window, &description, nullptr,
                                                      nullptr, &chain);
    if (FAILED(created) && created != DXGI_ERROR_DEVICE_REMOVED) {
        // No flip model (an older OS): the blt model, one buffer, stretched while a resize is
        // pending. This is the path an old device takes.
        description.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        description.BufferCount = 1;
        description.Scaling = DXGI_SCALING_STRETCH;
        description.Flags = 0;
        flip = false;
        created = factory->CreateSwapChainForHwnd(device.d3d(), window, &description, nullptr,
                                                  nullptr, &chain);
    }
    if (FAILED(created)) {
        return std::unexpected(created == DXGI_ERROR_DEVICE_REMOVED
                                   ? rhi::SwapchainError::DeviceLost
                                   : rhi::SwapchainError::SurfaceLost);
    }
    factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
    try {
        return std::unique_ptr<rhi::Swapchain>(std::make_unique<D3d11Swapchain>(
            device, std::move(chain), desc, description.Flags, flip));
    } catch (const std::exception&) {
        // Creation reports errors as values (rhi.md): a failed GetBuffer is a lost surface.
        return std::unexpected(rhi::SwapchainError::SurfaceLost);
    }
}

} // namespace tessera::rendering::d3d11
