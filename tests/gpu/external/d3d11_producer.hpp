// SPDX-License-Identifier: MIT
//
// A D3D11 producer for the external-texture tests (Windows): it plays the video decoder. It writes
// frames into a shared texture on a given adapter and drives the shared fence from its own device.

#pragma once

#include "tessera/rendering/rhi/external_texture.hpp"
#include "yuv_reference.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace tessera::testing::external {

class D3d11Producer {
public:
    // `split` shares the planes of an NV12 or P010 picture as two textures.
    // Null, with a line on the error stream, when the adapter cannot run it.
    static std::unique_ptr<D3d11Producer> create(std::uint64_t adapter_luid,
                                                 rhi::ExternalTextureFormat format,
                                                 rhi::Extent2D extent, bool split = false);
    virtual ~D3d11Producer() = default;

    // The import request for the shared texture and fence.
    [[nodiscard]] virtual rhi::ExternalTextureDesc desc(rhi::YuvColorInfo color = {}) const = 0;

    // Queues the frame into the shared texture, on the GPU timeline. P010 gets each code times 4,
    // which is the same colour in the limited range.
    virtual void write(const Nv12Frame& frame) = 0;
    virtual void write_bgra(const std::vector<std::uint8_t>& texels) = 0;
    // GPU-side fence calls, flushed; neither blocks the CPU.
    virtual void signal(std::uint64_t value) = 0;
    virtual void wait(std::uint64_t value) = 0;
    // Holds everything queued after this call on the GPU timeline until open_gate(): a frame that
    // is published but not decoded yet.
    virtual void hold() = 0;
    virtual void open_gate() = 0;
    // The fence's completed value.
    [[nodiscard]] virtual std::uint64_t completed() const = 0;
};

} // namespace tessera::testing::external
