// SPDX-License-Identifier: MIT
//
// MapChartRaster: state, animation clocks and input. Drawing is in chart_map_draw.cpp.

#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_map_raster.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace tessera::ui::chart {

namespace {

float smooth(float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

} // namespace

MapChartRaster::MapChartRaster(path::PathRasterizer& rasterizer, const MapConfig& config)
    : rasterizer_(&rasterizer),
      config_(config),
      pack_(config.pack != nullptr ? config.pack : map_sample_pack()),
      drill_(config.spec.geometry,
             config.spec.root_label.empty() ? config.spec.geometry : config.spec.root_label),
      tween_(config.spec.options.animations) {
    if (config.width == 0 || config.height == 0 || config.width > kMaxChartRasterWidth ||
        config.height > kMaxChartRasterHeight ||
        static_cast<std::uint64_t>(config.width) * config.height * 4ULL > kMaxChartRasterBytes) {
        throw std::invalid_argument("map chart raster size is zero or over the budget");
    }
    pixels_.resize(static_cast<std::size_t>(config.width) * config.height * 4U);
    tween_.set_options(effective_options());
}

ChartAnimationOptions MapChartRaster::effective_options() const {
    ChartAnimationOptions o = config_.spec.options.animations;
    if (host_reduced_motion_) {
        o.reduced_motion = true;
    }
    return o;
}

bool MapChartRaster::motion_allowed() const {
    const ChartAnimationOptions o = effective_options();
    return o.enabled && !o.reduced_motion;
}

void MapChartRaster::set_spec(const MapSpec& spec) {
    const bool same_root = spec.geometry == config_.spec.geometry;
    config_.spec = spec;
    config_.spec.options.cluster.zoom = cam_active_ ? cam_to_[0] : cam_zoom_; // the raster owns it
    if (!same_root) {
        drill_ =
            MapDrillState(spec.geometry, spec.root_label.empty() ? spec.geometry : spec.root_label);
        trans_ = {};
    } else if (pack_->geometries.find(drill_.current_geometry()) == nullptr) {
        drill_ =
            MapDrillState(spec.geometry, spec.root_label.empty() ? spec.geometry : spec.root_label);
    }
    rebuild_needed_ = true;
    invalid_ = true;
}

void MapChartRaster::rebuild() {
    MapScene previous = std::move(scene_);
    std::size_t focus_key = kMatrixNone;
    const bool had_focus = focus_ < previous.items.size();
    if (had_focus) {
        focus_key = previous.items[focus_].key;
    }
    const bool first = !scene_ready_;
    scene_ =
        build_map_scene(config_.spec, *pack_, drill_, config_.width, config_.height, config_.text);
    key_index_.clear();
    for (std::size_t i = 0; i < scene_.items.size(); ++i) {
        key_index_.emplace_back(scene_.items[i].key, i);
    }
    std::sort(key_index_.begin(), key_index_.end());
    const auto find_key = [&](std::size_t key) {
        const auto it = std::lower_bound(key_index_.begin(), key_index_.end(), key,
                                         [](const auto& p, std::size_t k) { return p.first < k; });
        return it != key_index_.end() && it->first == key ? it->second : kMatrixNone;
    };
    focus_ = had_focus ? find_key(focus_key) : kMatrixNone;
    hover_ = kMatrixNone;
    tween_.clear_hover();
    const ChartAnimationOptions eff = effective_options();
    const bool animate = motion_allowed();
    const bool dynamic = animate && eff.dynamic;
    morph_target_ = scene_.tiles ? 1.0f : 0.0f;
    if (first || !dynamic) {
        morph_ = morph_target_;
    }
    prev_fill_.clear();
    color_t_ = 1.0f;
    if (!first && !pending_transition_ && dynamic && previous.geometry == scene_.geometry) {
        for (const MapItem& it : previous.items) {
            prev_fill_.emplace_back(it.key, it.fill);
        }
        std::sort(prev_fill_.begin(), prev_fill_.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        color_t_ = 0.0f;
    }
    if (pending_transition_) {
        pending_transition_ = false;
        trans_.active = dynamic;
        trans_.elapsed_ms = 0.0;
        trans_.duration_ms = eff.dynamic_speed_ms;
        if (!dynamic) {
            trans_.old_scene = {};
        }
    }
    start_tween(first);
    scene_ready_ = true;
    rebuild_text();
    invalid_ = true;
}

void MapChartRaster::start_tween(bool first) {
    records_.clear();
    for (const MapItem& it : scene_.items) {
        ChartTweenRecord r;
        r.key = it.key;
        r.rect = it.rect;
        records_.push_back(r);
    }
    const ChartAnimationOptions eff = effective_options();
    tween_.set_options(eff);
    const bool animate = motion_allowed() && !records_.empty();
    if (!first) {
        if (trans_.active || !animate) {
            tween_.start(records_, ChartInitialDraw::None);
            motion_left_ms_ = 0.0;
        } else {
            tween_.update(records_);
            motion_left_ms_ = tween_.remaining_ms();
        }
        return;
    }
    if (!animate) {
        tween_.start(records_, ChartInitialDraw::None);
        motion_left_ms_ = 0.0;
        return;
    }
    if (scene_.kind == MapKind::Arcs) {
        tween_.start(records_, ChartInitialDraw::LineDraw);
    } else {
        std::vector<ChartTweenRecord> from = records_;
        for (ChartTweenRecord& r : from) {
            r.rect = {r.rect.x + r.rect.width * 0.5f, r.rect.y + r.rect.height * 0.5f, 0.0f, 0.0f};
            r.opacity = 0.0f;
        }
        ChartAnimationOptions pop = eff;
        pop.dynamic = true;
        pop.dynamic_speed_ms = eff.speed_ms;
        tween_.start(from, ChartInitialDraw::None);
        tween_.set_options(pop);
        tween_.update(records_);
        tween_.set_options(eff);
    }
    motion_left_ms_ = tween_.remaining_ms();
}

void MapChartRaster::rebuild_text() {
    runs_ = scene_.labels;
    if (config_.text.backend == nullptr) {
        return;
    }
    const float s = config_.text.scale > 0.0f ? config_.text.scale : 1.0f;
    const ChartTextPalette tp = companion_text_palette(config_.spec.options.dark);
    for (const MapLegendEntry& e : scene_.legend) {
        if (!e.text.empty()) {
            runs_.push_back(chart_text_run(
                e.text, 11.0f * s, e.text_at.x, e.text_at.y,
                scene_.rtl ? ChartTextAnchor::End : ChartTextAnchor::Start, tp.muted));
        }
    }
}

ChartRasterUpdate MapChartRaster::update() {
    ChartRasterUpdate result;
    if (!scene_ready_ || rebuild_needed_) {
        rebuild_needed_ = false;
        rebuild();
    }
    if (!invalid_) {
        return result;
    }
    draw();
    result.changed = true;
    result.full = true;
    result.band_count = 1;
    result.bands[0] = ChartColumnBand{0, config_.width};
    return result;
}

bool MapChartRaster::animating() const noexcept {
    if (!scene_ready_) {
        return false;
    }
    const MapOptions& o = config_.spec.options;
    const bool anim = config_.spec.options.animations.enabled && !host_reduced_motion_ &&
                      !config_.spec.options.animations.reduced_motion;
    const bool beads = anim && scene_.kind == MapKind::Arcs && o.flow_beads && o.beads > 0 &&
                       !scene_.loading && !scene_.empty && motion_left_ms_ <= 0.0;
    return tween_.is_active() || trans_.active || morph_ != morph_target_ || color_t_ < 1.0f ||
           cam_active_ || beads || (anim && scene_.loading);
}

bool MapChartRaster::advance(double dt_ms) {
    if (!scene_ready_ || !std::isfinite(dt_ms) || dt_ms <= 0.0) {
        return false;
    }
    const ChartAnimationOptions eff = effective_options();
    const double dyn = std::max(1.0, eff.dynamic_speed_ms);
    bool changed = tween_.advance(dt_ms);
    if (changed) {
        motion_left_ms_ = std::max(0.0, motion_left_ms_ - dt_ms);
    }
    if (trans_.active) {
        trans_.elapsed_ms += dt_ms;
        if (trans_.elapsed_ms >= trans_.duration_ms) {
            trans_.active = false;
            trans_.old_scene = {};
        }
        changed = true;
    }
    if (morph_ != morph_target_) {
        const float step = static_cast<float>(dt_ms / dyn);
        morph_ = morph_ < morph_target_ ? std::min(morph_target_, morph_ + step)
                                        : std::max(morph_target_, morph_ - step);
        changed = true;
    }
    if (color_t_ < 1.0f) {
        color_t_ = std::min(1.0f, color_t_ + static_cast<float>(dt_ms / dyn));
        changed = true;
    }
    if (cam_active_) {
        cam_ms_ += dt_ms;
        const float u = smooth(static_cast<float>(cam_ms_ / 200.0));
        cam_zoom_ = cam_from_[0] + (cam_to_[0] - cam_from_[0]) * u;
        cam_pan_x_ = cam_from_[1] + (cam_to_[1] - cam_from_[1]) * u;
        cam_pan_y_ = cam_from_[2] + (cam_to_[2] - cam_from_[2]) * u;
        cam_active_ = cam_ms_ < 200.0;
        changed = true;
    }
    const MapOptions& o = config_.spec.options;
    if (eff.enabled && !eff.reduced_motion) {
        if (scene_.kind == MapKind::Arcs && o.flow_beads && o.beads > 0 && !scene_.loading &&
            !scene_.empty && motion_left_ms_ <= 0.0) {
            flow_ms_ = std::fmod(flow_ms_ + dt_ms, std::max(100.0, o.flow_period_ms));
            changed = true;
        }
        if (scene_.loading) {
            loading_ms_ = std::fmod(loading_ms_ + dt_ms, std::max(200.0, o.loading_period_ms));
            changed = true;
        }
    }
    if (changed) {
        invalid_ = true;
    }
    return changed;
}

void MapChartRaster::set_reduced_motion(bool reduced) {
    host_reduced_motion_ = reduced;
    tween_.set_options(effective_options());
    if (reduced) {
        tween_.finish();
        trans_ = {};
        morph_ = morph_target_;
        color_t_ = 1.0f;
        if (cam_active_) {
            cam_zoom_ = cam_to_[0];
            cam_pan_x_ = cam_to_[1];
            cam_pan_y_ = cam_to_[2];
            cam_active_ = false;
        }
        flow_ms_ = 0.0;
        motion_left_ms_ = 0.0;
    }
    invalid_ = true;
}

} // namespace tessera::ui::chart
