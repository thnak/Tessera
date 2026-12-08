// SPDX-License-Identifier: MIT

#include "tessera/ui/map/map_view.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace tessera::ui::map {

MapView::MapView(TileSource source, TileFetcher fetcher, runtime::CompletionQueue& completions,
                 Config config)
    : view_(config.viewport),
      initial_(config.viewport),
      config_(config),
      cache_(config.cache_bytes),
      loader_(std::move(source), std::move(fetcher), completions, cache_, config.loader) {
    view_.tile_size = loader_.source().tile_size;
    view_.min_zoom = std::max(view_.min_zoom, 0.0);
    // Past the source's last level the tiles are scaled up; allow two levels of overzoom.
    view_.max_zoom = std::min(view_.max_zoom, static_cast<double>(loader_.source().max_zoom) + 2.0);
    view_.clamp();
    initial_ = view_;
    loader_.set_on_loaded([this] { redraw_ = true; });
}

void MapView::changed() {
    redraw_ = true;
}

void MapView::set_view(LatLng center, double zoom) {
    zoom_anim_.active = false;
    view_.center = center;
    view_.zoom = zoom;
    view_.clamp();
    changed();
}

void MapView::fit_bounds(LatLng sw, LatLng ne, double padding) {
    zoom_anim_.active = false;
    view_.fit_bounds(sw, ne, padding);
    changed();
}

void MapView::resize(double width, double height) {
    if (width == view_.width && height == view_.height) {
        return;
    }
    view_.width = width;
    view_.height = height;
    view_.clamp();
    changed();
}

void MapView::set_reduced_motion(bool reduced) {
    config_.reduced_motion = reduced;
    if (reduced && zoom_anim_.active) {
        // Jump to the end state now, as the reduced-motion contract says.
        view_.zoom_about(zoom_anim_.to, zoom_anim_.anchor);
        zoom_anim_.active = false;
        changed();
    }
}

bool MapView::add_marker(Marker marker) {
    const bool ok = markers_.add(std::move(marker));
    if (ok) {
        changed();
    }
    return ok;
}

bool MapView::move_marker(std::uint32_t id, LatLng position) {
    const bool ok = markers_.move(id, position);
    if (ok) {
        changed();
    }
    return ok;
}

bool MapView::remove_marker(std::uint32_t id) {
    const bool ok = markers_.remove(id);
    if (ok) {
        if (focused_ && *focused_ == id) {
            focused_.reset();
        }
        changed();
    }
    return ok;
}

void MapView::zoom_to(double target, ScreenPoint anchor) {
    const double lo = std::max(view_.min_zoom, std::log2(view_.height / view_.tile_size));
    target = std::clamp(target, lo, std::max(lo, view_.max_zoom));
    if (config_.reduced_motion || config_.zoom_animation_ms <= 0.0) {
        zoom_anim_.active = false;
        view_.zoom_about(target, anchor);
        changed();
        return;
    }
    if (target == view_.zoom && !zoom_anim_.active) {
        return;
    }
    zoom_anim_ = {true, view_.zoom, target, 0.0, anchor};
}

bool MapView::advance(double dt_ms) {
    if (!zoom_anim_.active || !(dt_ms > 0.0)) {
        return false;
    }
    zoom_anim_.elapsed_ms += dt_ms;
    const double t = std::min(zoom_anim_.elapsed_ms / config_.zoom_animation_ms, 1.0);
    const double inv = 1.0 - t;
    const double eased = 1.0 - inv * inv * inv; // ease-out cubic
    view_.zoom_about(zoom_anim_.from + (zoom_anim_.to - zoom_anim_.from) * eased,
                     zoom_anim_.anchor);
    if (t >= 1.0) {
        zoom_anim_.active = false;
    }
    changed();
    return true;
}

void MapView::sync_tiles() {
    plan_.clear();
    plan_tiles(view_, loader_.source(), plan_);
    std::vector<TileId> wanted;
    wanted.reserve(plan_.size());
    for (const VisibleTile& t : plan_) {
        wanted.push_back(t.id);
    }
    if (wanted == last_wanted_) {
        return;
    }
    last_wanted_ = wanted;
    loader_.request(wanted);
}

RasterStats MapView::render(MapImage& image) {
    sync_tiles();
    redraw_ = false;
    return compose_map(view_, loader_.source(), cache_, markers_, focused_, config_.style, image);
}

} // namespace tessera::ui::map
