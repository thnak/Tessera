// SPDX-License-Identifier: MIT

#pragma once

namespace tessera::rendering::rhi {
class ExternalTexture;
} // namespace tessera::rendering::rhi

namespace tessera::ui::paint {

// Where a `TextureDraw` gets a picture another producer owns (a video decoder, issue #1302). The
// paint cache replays a recorded draw without asking the node again, so the draw names the source
// and not the texture: a replay samples the picture that is current at that moment.
//
// Borrowed by the recorded draw. The owner marks its node paint-dirty before it goes away.
class ExternalTextureSource {
public:
    // The picture to sample, or null for none (the draw then records nothing).
    [[nodiscard]] virtual rendering::rhi::ExternalTexture* external_texture() noexcept = 0;
    // The quad was recorded into the current command list: the source runs the fence handshake
    // (`acquire`, then `release`) here. Not called when the renderer refused the texture.
    virtual void external_texture_sampled() noexcept = 0;

protected:
    ~ExternalTextureSource() = default;
};

} // namespace tessera::ui::paint
