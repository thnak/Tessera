// SPDX-License-Identifier: MIT

#pragma once

#include "d3d11_internal.hpp"

namespace tessera::rendering::d3d11 {

// An offscreen color target: one 1-sample texture that is both a render target and a shader
// resource, so a sampled bind (slice 3) reads it with no resolve or copy. MSAA and depth arrive in
// later slices and are refused at creation until then.
class D3d11RenderTarget final : public rhi::RenderTarget {
public:
    D3d11RenderTarget(D3d11Device& device, const rhi::RenderTargetDesc& desc);
    ~D3d11RenderTarget() override;
    // Wraps a swapchain image: presentable, no shader-resource view (a swapchain image is neither
    // sampled nor a copy source).
    D3d11RenderTarget(D3d11Device& device, ComPtr<ID3D11Texture2D> image, rhi::Extent2D extent,
                      rhi::TextureFormat format);

    [[nodiscard]] rhi::Extent2D extent() const override {
        return extent_;
    }
    [[nodiscard]] rhi::TextureFormat format() const override {
        return format_;
    }
    [[nodiscard]] bool presentable() const override {
        return presentable_;
    }
    [[nodiscard]] std::uint32_t sample_count() const override {
        return samples_;
    }
    [[nodiscard]] rhi::Filter filter() const override {
        return filter_;
    }
    [[nodiscard]] rhi::AddressMode address() const override {
        return address_;
    }

    [[nodiscard]] ID3D11Texture2D* resource() const {
        return texture_.Get();
    }
    // The view a pass renders into: the multisample image of a 4x target, else the image itself.
    [[nodiscard]] ID3D11RenderTargetView* rtv() const {
        return msaa_rtv_ != nullptr ? msaa_rtv_.Get() : rtv_.Get();
    }
    // Resolves a 4x target's multisample image into the image everything else reads. Locked by the
    // caller; a no-op for a 1-sample target.
    void resolve(ID3D11DeviceContext* context) const;
    [[nodiscard]] ID3D11ShaderResourceView* srv() const {
        return srv_.Get();
    }
    [[nodiscard]] ID3D11SamplerState* sampler() const {
        return sampler_.Get();
    }
    // True once a pass has drawn into it or a copy has written it; a sampled bind needs this.
    [[nodiscard]] bool has_content() const {
        return has_content_;
    }
    void mark_content() {
        has_content_ = true;
    }

private:
    ComPtr<ID3D11Texture2D> texture_;
    ComPtr<ID3D11RenderTargetView> rtv_;
    ComPtr<ID3D11Texture2D> msaa_;
    ComPtr<ID3D11RenderTargetView> msaa_rtv_;
    ComPtr<ID3D11ShaderResourceView> srv_;
    ComPtr<ID3D11SamplerState> sampler_;
    rhi::Extent2D extent_;
    rhi::TextureFormat format_ = rhi::TextureFormat::R8G8B8A8Unorm;
    rhi::Filter filter_ = rhi::Filter::Linear;
    rhi::AddressMode address_ = rhi::AddressMode::ClampToEdge;
    std::uint32_t samples_ = 1;
    D3d11Device* accounted_ = nullptr; // null for a swapchain image, which the driver owns
    std::int64_t bytes_ = 0;
    bool has_content_ = false;
    bool presentable_ = false;
};

// Records into the device's immediate context. D3D11 has no separate recording object for the
// immediate path, so each call executes in order at record time and the GPU runs it asynchronously;
// `submit_async` flushes and arms an event query, `is_complete` polls it, `submit` also waits.
std::unique_ptr<rhi::CommandList> make_command_list(D3d11Device& device);

} // namespace tessera::rendering::d3d11
