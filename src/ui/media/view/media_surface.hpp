// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/gpu/quarter_turn.hpp"
#include "tessera/rendering/rhi/external_texture.hpp"
#include "tessera/ui/media/media_frame.hpp"
#include "tessera/ui/paint/external_texture_source.hpp"
#include "tessera/ui/paint/image_draw.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace tessera::rendering::rhi {
class Device;
class Texture;
} // namespace tessera::rendering::rhi

namespace tessera::ui {
class Node;
} // namespace tessera::ui

namespace tessera::ui::paint {
class PaintSink;
} // namespace tessera::ui::paint

namespace tessera::ui::media {

class MediaPlayer;

// The `surface` part of a `Video`: imports the pictures of its player and draws the current one.
// A provider lends a few texture slots over and over, so an import is kept per slot until the
// provider changes its pool; steady playback imports nothing.
// A picture in system memory is uploaded into one texture of the surface instead.
class MediaSurface final : public paint::ExternalTextureSource {
public:
    MediaSurface();
    ~MediaSurface();
    void set_node(Node* node) noexcept {
        node_ = node;
    }
    [[nodiscard]] Node* node() const noexcept {
        return node_;
    }
    void set_player(MediaPlayer* player);
    [[nodiscard]] const MediaPlayer* player() const noexcept {
        return player_;
    }
    void set_fit(paint::ImageFit fit);

    // After every player tick: takes the current picture and marks the node when it changed.
    // `device` may be null.
    void refresh(rendering::rhi::Device* device);
    // Something to draw; without it the poster shows.
    [[nodiscard]] bool has_picture() const noexcept {
        return current_ != nullptr || shown_upload_ != nullptr;
    }
    // The device refused a picture (no NV12 sampling, a foreign adapter). Set once.
    [[nodiscard]] bool refused() const noexcept {
        return refused_;
    }

    void paint(const rendering::rhi::Rect& box, float opacity, paint::PaintSink& sink);
    void drop_imports();

    // --- paint::ExternalTextureSource ----------------------------------------------------------
    [[nodiscard]] rendering::rhi::ExternalTexture* external_texture() noexcept override {
        return current_;
    }
    void external_texture_sampled() noexcept override;

private:
    struct Import {
        std::uint32_t slot = 0;
        std::uint64_t handle = 0;
        std::unique_ptr<rendering::rhi::ExternalTexture> texture;
    };

    [[nodiscard]] rendering::rhi::ExternalTexture* import(rendering::rhi::Device& device,
                                                          const VideoFrame& frame);
    void mark_dirty();
    // Copies the pixels into `upload_`; null when the device cannot take them now.
    [[nodiscard]] rendering::rhi::Texture* upload(rendering::rhi::Device& device,
                                                  const VideoPixels& pixels);

    Node* node_ = nullptr;
    MediaPlayer* player_ = nullptr;
    paint::ImageFit fit_ = paint::ImageFit::Contain;
    std::vector<Import> imports_;
    std::uint64_t pool_ = 0;
    std::uint64_t session_ = 0; // the player's handle the imports belong to
    std::uint64_t serial_ = 0;
    rendering::rhi::ExternalTexture* current_ = nullptr;
    std::unique_ptr<rendering::rhi::Texture> upload_;
    rendering::rhi::Texture* shown_upload_ = nullptr;
    float visible_width_ = 0.0F;
    float visible_height_ = 0.0F;
    rendering::gpu::QuarterTurn turn_ = rendering::gpu::QuarterTurn::None;
    bool stale_ = true;
    bool refused_ = false;
};

} // namespace tessera::ui::media
