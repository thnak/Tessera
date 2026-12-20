// SPDX-License-Identifier: MIT

#pragma once

#include "d3d11_internal.hpp"

namespace tessera::rendering::d3d11 {

// A render pipeline: the shader pair, input layout, blend, rasterizer and depth state, created
// once. Push constants are one dynamic constant buffer at b0 that the command list fills.
class D3d11Pipeline final : public rhi::Pipeline {
public:
    D3d11Pipeline(D3d11Device& device, const rhi::PipelineDesc& desc);

    [[nodiscard]] std::uint32_t sample_count() const override {
        return samples_;
    }
    [[nodiscard]] bool declares_storage_buffer() const override {
        return storage_;
    }

    [[nodiscard]] ID3D11VertexShader* vertex_shader() const {
        return vs_.Get();
    }
    [[nodiscard]] ID3D11PixelShader* pixel_shader() const {
        return ps_.Get();
    }
    [[nodiscard]] ID3D11InputLayout* input_layout() const {
        return layout_.Get();
    }
    [[nodiscard]] ID3D11BlendState* blend_state() const {
        return blend_.Get();
    }
    [[nodiscard]] ID3D11RasterizerState* rasterizer_state() const {
        return raster_.Get();
    }
    [[nodiscard]] ID3D11DepthStencilState* depth_state() const {
        return depth_.Get();
    }
    [[nodiscard]] std::uint32_t stride() const {
        return stride_;
    }
    [[nodiscard]] std::uint32_t push_constant_size() const {
        return push_size_;
    }
    [[nodiscard]] bool samples_texture() const {
        return texture_;
    }

private:
    ComPtr<ID3D11VertexShader> vs_;
    ComPtr<ID3D11PixelShader> ps_;
    ComPtr<ID3D11InputLayout> layout_;
    ComPtr<ID3D11BlendState> blend_;
    ComPtr<ID3D11RasterizerState> raster_;
    ComPtr<ID3D11DepthStencilState> depth_;
    std::uint32_t stride_ = 0;
    std::uint32_t push_size_ = 0;
    std::uint32_t samples_ = 1;
    bool storage_ = false;
    bool texture_ = false;
};

} // namespace tessera::rendering::d3d11
