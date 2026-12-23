// SPDX-License-Identifier: MIT

#include "media_surface.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/resources.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/media/media_player.hpp"
#include "tessera/ui/paint/image_fit.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/paint/texture_draw.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <exception>
#include <utility>

namespace tessera::ui::media {

namespace gpu = rendering::gpu;
namespace rhi = rendering::rhi;

namespace {

// The part `shown` of the upright picture, in the axes of the texture that is turned to show it.
// Both are fractions of the picture.
[[nodiscard]] rhi::Rect before_turn(const rhi::Rect& shown, gpu::QuarterTurn turn) noexcept {
    switch (turn) {
    case gpu::QuarterTurn::Cw90:
        return {shown.y, 1.0F - shown.right(), shown.height, shown.width};
    case gpu::QuarterTurn::Cw180:
        return {1.0F - shown.right(), 1.0F - shown.bottom(), shown.width, shown.height};
    case gpu::QuarterTurn::Cw270:
        return {1.0F - shown.bottom(), shown.x, shown.height, shown.width};
    case gpu::QuarterTurn::None:
        break;
    }
    return shown;
}

} // namespace

MediaSurface::MediaSurface() = default;
MediaSurface::~MediaSurface() = default;

void MediaSurface::set_player(MediaPlayer* player) {
    player_ = player;
    drop_imports();
}

void MediaSurface::set_fit(paint::ImageFit fit) {
    if (fit_ != fit) {
        fit_ = fit;
        mark_dirty();
    }
}

void MediaSurface::mark_dirty() {
    if (node_ != nullptr) {
        node_->mark_dirty(Dirty::Paint | Dirty::Render);
    }
}

void MediaSurface::drop_imports() {
    imports_.clear();
    stale_ = true;
    const bool had_picture = has_picture();
    current_ = nullptr;
    shown_upload_ = nullptr;
    upload_.reset();
    if (had_picture) {
        mark_dirty();
    }
}

void MediaSurface::refresh(rhi::Device* device) {
    const VideoFrame* frame = player_ != nullptr ? player_->current_frame() : nullptr;
    const std::uint64_t serial = player_ != nullptr ? player_->frame_serial() : 0;
    if (!stale_ && serial == serial_) {
        return;
    }
    const bool had_picture = has_picture();
    serial_ = serial;
    stale_ = false;
    if (frame == nullptr || device == nullptr) {
        // Look again at the next tick when only the device is missing.
        stale_ = frame != nullptr;
        current_ = nullptr;
        shown_upload_ = nullptr;
    } else if (frame->pixels != nullptr) {
        current_ = nullptr;
        shown_upload_ = upload(*device, *frame->pixels);
        visible_width_ = static_cast<float>(frame->pixels->width);
        visible_height_ = static_cast<float>(frame->pixels->height);
        turn_ = gpu::QuarterTurn::None;
    } else {
        shown_upload_ = nullptr;
        if (session_ != player_->handle() || pool_ != frame->pool) {
            imports_.clear();
            session_ = player_->handle();
            pool_ = frame->pool;
        }
        current_ = import(*device, *frame);
        const rhi::Extent2D extent = frame->texture.extent;
        visible_width_ =
            static_cast<float>(frame->visible_width != 0 ? frame->visible_width : extent.width);
        visible_height_ =
            static_cast<float>(frame->visible_height != 0 ? frame->visible_height : extent.height);
        turn_ = frame->turn;
    }
    if (had_picture || has_picture()) {
        mark_dirty();
    }
}

rhi::Texture* MediaSurface::upload(rhi::Device& device, const VideoPixels& pixels) {
    if (pixels.data == nullptr || pixels.width == 0 || pixels.height == 0) {
        return nullptr;
    }
    try {
        if (upload_ == nullptr || upload_->extent().width != pixels.width ||
            upload_->extent().height != pixels.height) {
            rhi::TextureDesc desc;
            desc.extent = {pixels.width, pixels.height};
            desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
            desc.filter = rhi::Filter::Linear;
            upload_ = device.create_texture(desc);
        }
        upload_->write_region(rhi::TextureRegion{0, 0, pixels.width, pixels.height}, pixels.data,
                              pixels.row_pitch);
    } catch (const std::exception&) {
        upload_.reset();
        // A lost device is not a refusal: the recovered one uploads again.
        if (device.status() == rhi::DeviceStatus::Ready) {
            refused_ = true;
        } else {
            stale_ = true;
        }
        return nullptr;
    }
    return upload_.get();
}

rhi::ExternalTexture* MediaSurface::import(rhi::Device& device, const VideoFrame& frame) {
    const auto found = std::find_if(imports_.begin(), imports_.end(), [&frame](const Import& kept) {
        return kept.slot == frame.slot;
    });
    if (found != imports_.end() && found->handle == frame.texture.handle) {
        return found->texture.get();
    }
    if (found != imports_.end()) {
        imports_.erase(found);
    }
    if (rhi::is_yuv_format(frame.texture.format) && !device.external_texture_caps().nv12_sampling) {
        refused_ = true;
        return nullptr;
    }
    std::expected<std::unique_ptr<rhi::ExternalTexture>, rhi::ExternalTextureError> imported =
        device.import_external_texture(frame.texture);
    if (!imported) {
        // A lost device is not a refusal: the recovered one imports again.
        if (imported.error() == rhi::ExternalTextureError::DeviceLost) {
            stale_ = true;
        } else {
            refused_ = true;
        }
        return nullptr;
    }
    imports_.push_back(Import{frame.slot, frame.texture.handle, std::move(*imported)});
    return imports_.back().texture.get();
}

void MediaSurface::external_texture_sampled() noexcept {
    // Every quad waits for the last value on the slot's fence, the renderer's own included, so the
    // values the two sides signal never go backwards.
    current_->acquire(player_->frame_sync_value());
    player_->note_frame_sampled(current_->release());
}

void MediaSurface::paint(const rhi::Rect& box, float opacity, paint::PaintSink& sink) {
    if (!has_picture() || !(opacity > 0.0F)) {
        return;
    }
    const bool swapped = gpu::swaps_axes(turn_);
    const paint::ImagePlacement placement =
        paint::image_fit_placement(box, swapped ? visible_height_ : visible_width_,
                                   swapped ? visible_width_ : visible_height_, fit_);
    if (!placement.visible) {
        return;
    }
    // The decoder pads its textures; only the visible part is the picture.
    const rhi::Extent2D extent = current_ != nullptr ? current_->extent() : shown_upload_->extent();
    const float scale_x = visible_width_ / static_cast<float>(extent.width);
    const float scale_y = visible_height_ / static_cast<float>(extent.height);
    paint::TextureDraw draw;
    draw.rect = placement.dest;
    if (current_ != nullptr) {
        draw.external = this;
    } else {
        draw.texture = shown_upload_; // borrowed: a new picture marks the node dirty
    }
    const rhi::Rect uv = before_turn(placement.uv, turn_);
    draw.uv = {uv.x * scale_x, uv.y * scale_y, uv.width * scale_x, uv.height * scale_y};
    draw.turn = turn_;
    draw.tint = {1.0F, 1.0F, 1.0F, std::clamp(opacity, 0.0F, 1.0F)};
    sink.draw_texture(draw);
}

} // namespace tessera::ui::media
