// SPDX-License-Identifier: MIT

#include "media_surface.hpp"
#include "tessera/ui/media/media_host.hpp"

#include <algorithm>
#include <utility>

namespace tessera::ui::media {

MediaHost::MediaHost(MediaService& service, runtime::Clock& clock, MediaHostConfig config)
    : service_(&service),
      clock_(&clock),
      config_(std::move(config)) {
    service_->set_host_wake([this] { request_wake(); });
}

MediaHost::~MediaHost() {
    service_->set_host_wake(nullptr);
}

void MediaHost::request_wake() {
    // Providers wake often; only the first one since the last tick has to reach the window.
    if (!wake_pending_.exchange(true, std::memory_order_acq_rel) && config_.wake) {
        config_.wake();
    }
}

void MediaHost::add_surface(MediaSurface& surface) {
    if (std::find(surfaces_.begin(), surfaces_.end(), &surface) == surfaces_.end()) {
        surfaces_.push_back(&surface);
    }
}

void MediaHost::remove_surface(const MediaSurface& surface) noexcept {
    std::erase(surfaces_, &surface);
}

std::vector<const MediaPlayer*> MediaHost::video_players() const {
    std::vector<const MediaPlayer*> players;
    for (const MediaSurface* surface : surfaces_) {
        if (surface->player() != nullptr) {
            players.push_back(surface->player());
        }
    }
    return players;
}

void MediaHost::paint_node_content(const Node& node, const rendering::rhi::Rect& border_box,
                                   float opacity, paint::PaintSink& sink) const {
    for (MediaSurface* surface : surfaces_) {
        if (surface->node() == &node) {
            surface->paint(border_box, opacity, sink);
            return;
        }
    }
}

void MediaHost::on_device_lost() {
    for (MediaSurface* surface : surfaces_) {
        surface->drop_imports();
    }
    // The posters come back with the next tick.
    request_wake();
}

} // namespace tessera::ui::media
