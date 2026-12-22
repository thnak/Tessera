// SPDX-License-Identifier: MIT

#include "plane_splitter.hpp"

#include <cstddef>

#if defined(TESSERA_HAS_PLANE_SPLIT)
#include "plane_split_dxbc.inc"
#endif

namespace tessera::platform::windows {

HRESULT PlaneSplitter::create([[maybe_unused]] ID3D11Device5& device,
                              [[maybe_unused]] rendering::rhi::Extent2D extent,
                              [[maybe_unused]] bool deep) {
#if defined(TESSERA_HAS_PLANE_SPLIT)
    extent_ = extent;
    HRESULT result =
        device.CreateComputeShader(kPlaneSplit, sizeof(kPlaneSplit), nullptr, &shader_);
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = extent.width;
    desc.Height = extent.height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = deep ? DXGI_FORMAT_P010 : DXGI_FORMAT_NV12;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (SUCCEEDED(result)) {
        result = device.CreateTexture2D(&desc, nullptr, &picture_);
    }
    // The format of the view names the plane.
    const std::array formats{deep ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM,
                             deep ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM};
    for (std::size_t plane = 0; plane < planes_.size() && SUCCEEDED(result); ++plane) {
        D3D11_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = formats[plane];
        view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        view.Texture2D.MipLevels = 1;
        result = device.CreateShaderResourceView(picture_.Get(), &view, &planes_[plane]);
    }
    return result;
#else
    return E_NOTIMPL;
#endif
}

void PlaneSplitter::split(ID3D11DeviceContext4& context, const PlaneTargets& targets) const {
    constexpr UINT kGroup = 8; // numthreads of the shader
    context.CSSetShader(shader_.Get(), nullptr, 0);
    for (std::size_t plane = 0; plane < planes_.size(); ++plane) {
        const UINT width = plane == 0 ? extent_.width : extent_.width / 2;
        const UINT height = plane == 0 ? extent_.height : extent_.height / 2;
        context.CSSetShaderResources(0, 1, planes_[plane].GetAddressOf());
        context.CSSetUnorderedAccessViews(0, 1, targets[plane].GetAddressOf(), nullptr);
        context.Dispatch((width + kGroup - 1) / kGroup, (height + kGroup - 1) / kGroup, 1);
    }
    // The next copy writes the picture, which must not be bound then.
    ID3D11ShaderResourceView* const no_source = nullptr;
    ID3D11UnorderedAccessView* const no_target = nullptr;
    context.CSSetShaderResources(0, 1, &no_source);
    context.CSSetUnorderedAccessViews(0, 1, &no_target, nullptr);
    context.CSSetShader(nullptr, nullptr, 0);
}

} // namespace tessera::platform::windows
