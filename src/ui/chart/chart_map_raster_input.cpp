// SPDX-License-Identifier: MIT
//
// MapChartRaster: the camera, the pointer and keyboard, and drilldown. State and the animation
// clocks are in chart_map_raster.cpp.

#include "tessera/ui/chart/chart_map_raster.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

// ---- camera --------------------------------------------------------------------------------

MapChartRaster::Xf MapChartRaster::camera() const noexcept {
    const float cx = scene_.plot.x + scene_.plot.width * 0.5f;
    const float cy = scene_.plot.y + scene_.plot.height * 0.5f;
    return {cam_zoom_, cx * (1.0f - cam_zoom_) + cam_pan_x_, cy * (1.0f - cam_zoom_) + cam_pan_y_};
}

path::PointF MapChartRaster::to_scene(path::PointF p) const noexcept {
    const Xf c = camera();
    return {(p.x - c.tx) / c.s, (p.y - c.ty) / c.s};
}

path::PointF MapChartRaster::to_raster(path::PointF p) const noexcept {
    return camera().apply(p);
}

void MapChartRaster::clamp_camera(float& zoom, float& px, float& py) const noexcept {
    zoom = std::clamp(zoom, 1.0f, std::max(1.0f, config_.spec.options.max_zoom));
    const float lx = scene_.plot.width * (zoom - 1.0f) * 0.5f;
    const float ly = scene_.plot.height * (zoom - 1.0f) * 0.5f;
    px = std::clamp(px, -lx, lx);
    py = std::clamp(py, -ly, ly);
}

void MapChartRaster::set_camera_target(float zoom, float px, float py) {
    clamp_camera(zoom, px, py);
    if (!motion_allowed()) {
        cam_zoom_ = zoom;
        cam_pan_x_ = px;
        cam_pan_y_ = py;
        cam_active_ = false;
    } else {
        cam_from_[0] = cam_zoom_;
        cam_from_[1] = cam_pan_x_;
        cam_from_[2] = cam_pan_y_;
        cam_to_[0] = zoom;
        cam_to_[1] = px;
        cam_to_[2] = py;
        cam_ms_ = 0.0;
        cam_active_ = true;
    }
    const MapClusterOptions& cl = config_.spec.options.cluster;
    if (cl.enabled && scene_.kind == MapKind::Bubble && cl.zoom != zoom) {
        // The cluster cell shrinks with the zoom, so the same places bin finer: a click on a
        // cluster expands it.
        config_.spec.options.cluster.zoom = zoom;
        rebuild_needed_ = true;
    }
    invalid_ = true;
}

bool MapChartRaster::zoom_by(path::PointF anchor, double factor) {
    if (!scene_ready_ || !config_.spec.options.zoom || !(factor > 0.0) || trans_.active) {
        return false;
    }
    const float z0 = cam_active_ ? cam_to_[0] : cam_zoom_;
    const float px0 = cam_active_ ? cam_to_[1] : cam_pan_x_;
    const float py0 = cam_active_ ? cam_to_[2] : cam_pan_y_;
    float z = std::clamp(z0 * static_cast<float>(factor), 1.0f,
                         std::max(1.0f, config_.spec.options.max_zoom));
    if (z == z0) {
        return false;
    }
    const float cx = scene_.plot.x + scene_.plot.width * 0.5f;
    const float cy = scene_.plot.y + scene_.plot.height * 0.5f;
    const float wx = cx + (anchor.x - cx - px0) / z0; // the scene point under the anchor
    const float wy = cy + (anchor.y - cy - py0) / z0;
    set_camera_target(z, anchor.x - cx - (wx - cx) * z, anchor.y - cy - (wy - cy) * z);
    return true;
}

bool MapChartRaster::pan_by(float dx, float dy) {
    if (!scene_ready_ || !config_.spec.options.zoom || trans_.active) {
        return false;
    }
    const float z = cam_active_ ? cam_to_[0] : cam_zoom_;
    const float px = (cam_active_ ? cam_to_[1] : cam_pan_x_) + dx;
    const float py = (cam_active_ ? cam_to_[2] : cam_pan_y_) + dy;
    float cz = z, cx = px, cy = py;
    clamp_camera(cz, cx, cy);
    if (cx == (cam_active_ ? cam_to_[1] : cam_pan_x_) &&
        cy == (cam_active_ ? cam_to_[2] : cam_pan_y_)) {
        return false;
    }
    set_camera_target(z, px, py);
    return true;
}

void MapChartRaster::reset_view() {
    if (scene_ready_ && (cam_zoom_ != 1.0f || cam_pan_x_ != 0.0f || cam_pan_y_ != 0.0f)) {
        set_camera_target(1.0f, 0.0f, 0.0f);
    }
}

// ---- pointer and keyboard -----------------------------------------------------------------

bool MapChartRaster::set_hover_point(path::PointF point) {
    if (!scene_ready_ || trans_.active) {
        return false;
    }
    const std::size_t idx = map_hit_test(scene_, to_scene(point), morph_);
    if (idx == hover_) {
        return false;
    }
    hover_ = idx;
    if (idx == kMatrixNone) {
        tween_.clear_hover();
    } else {
        tween_.set_hover(scene_.items[idx].key, true);
    }
    invalid_ = true;
    return true;
}

bool MapChartRaster::clear_hover() {
    if (hover_ == kMatrixNone) {
        return false;
    }
    hover_ = kMatrixNone;
    tween_.clear_hover();
    invalid_ = true;
    return true;
}

MapClick MapChartRaster::click(path::PointF point) {
    MapClick out;
    if (!scene_ready_ || trans_.active) {
        return out;
    }
    for (const MapCrumb& c : scene_.crumbs) {
        if (point.x >= c.rect.x && point.x <= c.rect.right() && point.y >= c.rect.y &&
            point.y <= c.rect.bottom()) {
            out.key = drill_.crumbs()[c.index].geometry_id;
            if (drill_to(c.index)) {
                out.kind = MapClick::Kind::Crumb;
            }
            return out;
        }
    }
    const std::size_t idx = map_hit_test(scene_, to_scene(point), morph_);
    if (idx == kMatrixNone) {
        return out;
    }
    const MapItem& it = scene_.items[idx];
    out.key = it.id;
    if (it.kind == MapItemKind::Bubble && it.count > 1 && zoom_by(to_raster(it.center), 2.0)) {
        out.kind = MapClick::Kind::Expand;
        return out;
    }
    if (it.kind == MapItemKind::Region && it.drillable && drill_into(it.id)) {
        out.kind = MapClick::Kind::Drill;
        return out;
    }
    const auto sel = std::find(selected_.begin(), selected_.end(), it.id);
    if (sel != selected_.end()) {
        selected_.erase(sel);
        out.kind = MapClick::Kind::Deselect;
    } else {
        selected_.push_back(it.id);
        out.kind = MapClick::Kind::Select;
    }
    invalid_ = true;
    return out;
}

bool MapChartRaster::set_focus(std::size_t item) {
    if (!scene_ready_ || item >= scene_.items.size() || item == focus_) {
        return false;
    }
    focus_ = item;
    invalid_ = true;
    return true;
}

ChartKeyNavResult MapChartRaster::key(ChartKey k) {
    ChartKeyNavResult r;
    if (!scene_ready_ || trans_.active) {
        return r;
    }
    const MapItemKind want = scene_.kind == MapKind::Arcs     ? MapItemKind::Arc
                             : scene_.kind == MapKind::Bubble ? MapItemKind::Bubble
                                                              : MapItemKind::Region;
    const auto& items = scene_.items;
    const auto first = [&]() {
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (items[i].kind == want) {
                return i;
            }
        }
        return kMatrixNone;
    };
    const auto last = [&]() {
        for (std::size_t i = items.size(); i-- > 0;) {
            if (items[i].kind == want) {
                return i;
            }
        }
        return kMatrixNone;
    };
    const auto move_to = [&](std::size_t to) {
        r.handled = true;
        if (to != kMatrixNone && to != focus_) {
            focus_ = to;
            r.moved = true;
            invalid_ = true;
        }
    };
    switch (k) {
    case ChartKey::Home:
        move_to(first());
        break;
    case ChartKey::End:
        move_to(last());
        break;
    case ChartKey::Left:
    case ChartKey::Right:
    case ChartKey::Up:
    case ChartKey::Down: {
        if (focus_ >= items.size()) {
            move_to(first());
            break;
        }
        const std::size_t dir = k == ChartKey::Left    ? 0
                                : k == ChartKey::Right ? 1
                                : k == ChartKey::Up    ? 2
                                                       : 3;
        move_to(items[focus_].nav[dir]);
        r.handled = true;
        break;
    }
    case ChartKey::Enter:
    case ChartKey::Space:
        if (focus_ < items.size()) {
            r.handled = true;
            const MapItem& it = items[focus_];
            if (k == ChartKey::Enter && it.kind == MapItemKind::Region && it.drillable) {
                r.activated = drill_into(it.id);
            } else if (k == ChartKey::Enter && it.kind == MapItemKind::Bubble && it.count > 1 &&
                       zoom_by(to_raster(it.center), 2.0)) {
                r.activated = true;
            } else {
                const auto sel = std::find(selected_.begin(), selected_.end(), it.id);
                if (sel != selected_.end()) {
                    selected_.erase(sel);
                } else {
                    selected_.push_back(it.id);
                }
                r.activated = true;
                invalid_ = true;
            }
        }
        break;
    case ChartKey::Escape:
        if (focus_ != kMatrixNone) {
            focus_ = kMatrixNone;
            r.handled = r.moved = true;
            invalid_ = true;
        } else if (drill_up()) {
            r.handled = r.moved = true;
        }
        break;
    }
    return r;
}

bool MapChartRaster::drill_key(MapDrillKey k) {
    return k == MapDrillKey::Home ? drill_to(0) : drill_up();
}

std::string MapChartRaster::live_text() const {
    return map_item_text(scene_, focus_);
}

std::vector<std::string> MapChartRaster::tooltip_lines() const {
    if (!config_.spec.options.tooltip) {
        return {};
    }
    return map_tooltip_lines(scene_, hover_ != kMatrixNone ? hover_ : focus_);
}

// ---- drilldown -----------------------------------------------------------------------------

void MapChartRaster::begin_transition(bool into, std::string region) {
    trans_.into = into;
    trans_.region = std::move(region);
    trans_.old_scene = scene_;
    pending_transition_ = true;
    cam_zoom_ = 1.0f;
    cam_pan_x_ = cam_pan_y_ = 0.0f;
    cam_active_ = false;
    selected_.clear();
    focus_ = kMatrixNone;
    rebuild_needed_ = true;
    invalid_ = true;
}

bool MapChartRaster::drill_into(std::string_view region_key) {
    if (!scene_ready_ || !config_.spec.options.drilldown) {
        return false;
    }
    MapDrillState next = drill_;
    if (!next.drill(pack_->geometries, region_key)) {
        return false;
    }
    begin_transition(true, std::string(region_key));
    drill_ = std::move(next);
    return true;
}

bool MapChartRaster::drill_up() {
    if (drill_.at_root()) {
        return false;
    }
    begin_transition(false, drill_.crumbs().back().region_key);
    return drill_.up();
}

bool MapChartRaster::drill_to(std::size_t crumb) {
    if (crumb + 1 >= drill_.crumbs().size()) {
        return false;
    }
    begin_transition(false, drill_.crumbs()[crumb + 1].region_key);
    return drill_.to_crumb(crumb);
}

} // namespace tessera::ui::chart
