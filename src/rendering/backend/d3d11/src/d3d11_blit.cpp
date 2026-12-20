// SPDX-License-Identifier: MIT

#include "d3d11_blit.hpp"
#include "d3d11_pipeline.hpp"
#include "d3d11_register_map.hpp"

#include <stdexcept>

namespace tessera::rendering::d3d11 {

void blit_render_targets(D3d11Device& device, const D3d11RenderTarget& source,
                         D3d11RenderTarget& destination, rhi::Filter filter) {
    if (source.sample_count() != 1 || destination.sample_count() != 1) {
        throw std::invalid_argument("blit_target: multisampled targets are not supported");
    }
    if (source.presentable()) {
        throw std::invalid_argument("blit_target: a swapchain image is not samplable");
    }
    if (!source.has_content()) {
        throw std::invalid_argument("blit_target: the source has no rendered content");
    }
    const D3d11Pipeline& blit = device.blit_pipeline();
    ID3D11SamplerState* sampler = device.blit_sampler(filter);
    const rhi::Extent2D extent = destination.extent();
    const D3D11_VIEWPORT viewport{
        0, 0, static_cast<float>(extent.width), static_cast<float>(extent.height), 0, 1};
    const D3D11_RECT scissor{0, 0, static_cast<LONG>(extent.width),
                             static_cast<LONG>(extent.height)};
    const auto guard = device.lock();
    ID3D11DeviceContext* context = device.context();
    ID3D11RenderTargetView* views[] = {destination.rtv()};
    context->OMSetRenderTargets(1, views, nullptr);
    context->RSSetViewports(1, &viewport);
    context->RSSetScissorRects(1, &scissor);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(blit.vertex_shader(), nullptr, 0);
    context->PSSetShader(blit.pixel_shader(), nullptr, 0);
    context->OMSetBlendState(blit.blend_state(), nullptr, 0xFFFFFFFFU);
    context->OMSetDepthStencilState(blit.depth_state(), 0);
    context->RSSetState(blit.rasterizer_state());
    ID3D11ShaderResourceView* images[] = {source.srv()};
    ID3D11SamplerState* samplers[] = {sampler};
    context->PSSetShaderResources(kTextureRegister, 1, images);
    context->PSSetSamplers(kSamplerRegister, 1, samplers);
    context->Draw(3, 0);
    ID3D11RenderTargetView* no_target[] = {nullptr};
    ID3D11ShaderResourceView* no_image[] = {nullptr};
    context->OMSetRenderTargets(1, no_target, nullptr);
    context->PSSetShaderResources(kTextureRegister, 1, no_image);
    destination.mark_content();
}

} // namespace tessera::rendering::d3d11
