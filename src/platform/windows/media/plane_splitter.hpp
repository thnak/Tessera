// SPDX-License-Identifier: MIT
//
// Turns a decoded NV12 or P010 picture into two single-plane textures, for a renderer whose driver
// does not lay out the planes of one texture as Direct3D does
// (docs/design/gpu/external-textures.md section 3). Decode thread only.

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"

#include <array>
#include <d3d11_4.h>
#include <wrl/client.h>

namespace tessera::platform::windows {

// Where the planes of one picture go: a writable view of the luma and one of the chroma texture.
using PlaneTargets = std::array<Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView>, 2>;

class PlaneSplitter {
public:
    // `E_NOTIMPL` in a build without the shader compiler of the Windows SDK.
    [[nodiscard]] HRESULT create(ID3D11Device5& device, rendering::rhi::Extent2D extent, bool deep);

    // The two-plane texture a picture is copied into first; a decoder's own cannot be read by a
    // shader.
    [[nodiscard]] ID3D11Texture2D& picture() const noexcept {
        return *picture_.Get();
    }
    // Queues the copies out of `picture()`. The caller holds the context's lock, because every
    // session draws from the same one.
    void split(ID3D11DeviceContext4& context, const PlaneTargets& targets) const;

private:
    rendering::rhi::Extent2D extent_;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> shader_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> picture_;
    std::array<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>, 2> planes_;
};

} // namespace tessera::platform::windows
