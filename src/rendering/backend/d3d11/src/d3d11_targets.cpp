// SPDX-License-Identifier: MIT

#include "d3d11_resources.hpp"
#include "d3d11_targets.hpp"

#include <stdexcept>
#include <utility>

namespace tessera::rendering::d3d11 {

D3d11RenderTarget::~D3d11RenderTarget() {
    if (accounted_ != nullptr) {
        accounted_->account(rhi::MemoryCategory::RenderTarget, -bytes_);
    }
}

D3d11RenderTarget::D3d11RenderTarget(D3d11Device& device, const rhi::RenderTargetDesc& desc)
    : extent_(desc.extent),
      format_(desc.format),
      filter_(desc.filter),
      address_(desc.address),
      samples_(desc.sample_count) {
    if (desc.extent.width == 0 || desc.extent.height == 0) {
        throw std::invalid_argument("create_render_target: extent must be non-zero");
    }
    if (!rhi::is_supported_sample_count(desc.sample_count)) {
        throw std::invalid_argument("create_render_target: sample count must be 1 or 4");
    }
    if (desc.depth_attachment) {
        if (!rhi::is_valid_depth_clear(desc.depth_clear)) {
            throw std::invalid_argument("create_render_target: depth_clear must be in [0, 1]");
        }
        throw std::runtime_error("create_render_target: depth attachments are not implemented yet "
                                 "(draw3d_capabilities().depth_attachment is false)");
    }
    if (desc.format == rhi::TextureFormat::Depth32Float) {
        throw std::invalid_argument("create_render_target: Depth32Float is not a color format");
    }
    if (!device.supports_sample_count(desc.format, desc.sample_count)) {
        throw std::runtime_error("create_render_target: this sample count is not supported");
    }
    D3D11_TEXTURE2D_DESC description{};
    description.Width = desc.extent.width;
    description.Height = desc.extent.height;
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = dxgi_format(desc.format);
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    check_hr(device.d3d()->CreateTexture2D(&description, nullptr, &texture_),
             "CreateTexture2D(render target)");
    check_hr(device.d3d()->CreateRenderTargetView(texture_.Get(), nullptr, &rtv_),
             "CreateRenderTargetView");
    check_hr(device.d3d()->CreateShaderResourceView(texture_.Get(), nullptr, &srv_),
             "CreateShaderResourceView");
    sampler_ = make_sampler(device, desc.filter, desc.address);
    // The resolved image, plus the multisample image of a 4x target (extent x texel x samples).
    bytes_ = static_cast<std::int64_t>(desc.extent.width) * desc.extent.height *
             static_cast<std::int64_t>(rhi::texture_format_bytes(desc.format)) *
             (samples_ > 1 ? static_cast<std::int64_t>(samples_) + 1 : 1);
    accounted_ = &device;
    device.account(rhi::MemoryCategory::RenderTarget, bytes_);
    if (samples_ > 1) {
        // A 4x target renders into a multisample image and resolves into `texture_` at the end of
        // the pass; readback and sampling see the resolved image.
        description.SampleDesc.Count = samples_;
        description.BindFlags = D3D11_BIND_RENDER_TARGET;
        check_hr(device.d3d()->CreateTexture2D(&description, nullptr, &msaa_),
                 "CreateTexture2D(multisample target)");
        check_hr(device.d3d()->CreateRenderTargetView(msaa_.Get(), nullptr, &msaa_rtv_),
                 "CreateRenderTargetView(multisample)");
    }
}

void D3d11RenderTarget::resolve(ID3D11DeviceContext* context) const {
    if (msaa_ != nullptr) {
        context->ResolveSubresource(texture_.Get(), 0, msaa_.Get(), 0, dxgi_format(format_));
    }
}

D3d11RenderTarget::D3d11RenderTarget(D3d11Device& device, ComPtr<ID3D11Texture2D> image,
                                     rhi::Extent2D extent, rhi::TextureFormat format)
    : texture_(std::move(image)),
      extent_(extent),
      format_(format),
      has_content_(true),
      presentable_(true) {
    check_hr(device.d3d()->CreateRenderTargetView(texture_.Get(), nullptr, &rtv_),
             "CreateRenderTargetView(swapchain image)");
}

} // namespace tessera::rendering::d3d11
