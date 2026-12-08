// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_matrix_raster.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace tessera::ui::chart {

MatrixChartRaster::MatrixChartRaster(path::PathRasterizer& rasterizer, const MatrixConfig& config)
    : rasterizer_(&rasterizer),
      config_(config),
      tween_(config.spec.options.animations) {
    if (config.width == 0 || config.height == 0 || config.width > kMaxChartRasterWidth ||
        config.height > kMaxChartRasterHeight ||
        static_cast<std::uint64_t>(config.width) * config.height * 4ULL > kMaxChartRasterBytes) {
        throw std::invalid_argument("matrix chart raster size is zero or over the budget");
    }
    pixels_.resize(static_cast<std::size_t>(config.width) * config.height * 4U);
    tween_.set_options(effective_options());
}

ChartAnimationOptions MatrixChartRaster::effective_options() const {
    ChartAnimationOptions o = config_.spec.options.animations;
    if (host_reduced_motion_) {
        o.reduced_motion = true;
    }
    return o;
}

void MatrixChartRaster::set_spec(const MatrixSpec& spec) {
    config_.spec = spec;
    rebuild_needed_ = true;
    invalid_ = true;
}

void MatrixChartRaster::collect_records(std::vector<ChartTweenRecord>& out) const {
    out.clear();
    out.reserve(scene_.items.size());
    for (const MatrixItem& it : scene_.items) {
        ChartTweenRecord r;
        r.key = it.key;
        r.rect = it.rect;
        r.opacity = it.opacity;
        out.push_back(r);
    }
}

const MatrixItem* MatrixChartRaster::find_item(std::size_t key) const {
    const auto it = std::lower_bound(key_index_.begin(), key_index_.end(), key,
                                     [](const auto& p, std::size_t k) { return p.first < k; });
    if (it != key_index_.end() && it->first == key) {
        return &scene_.items[it->second];
    }
    const auto g = std::lower_bound(ghosts_.begin(), ghosts_.end(), key,
                                    [](const MatrixItem& m, std::size_t k) { return m.key < k; });
    return g != ghosts_.end() && g->key == key ? &*g : nullptr;
}

void MatrixChartRaster::rebuild() {
    // Remember what the old scene held, so focus follows its item and leaving items can fade.
    std::vector<MatrixItem> previous = std::move(scene_.items);
    std::size_t focus_key = kMatrixNone;
    const bool had_focus = focus_ < previous.size();
    if (had_focus) {
        focus_key = previous[focus_].key;
    }
    const bool first = !scene_ready_;
    scene_ = build_matrix_scene(config_.spec, config_.width, config_.height, config_.text);
    key_index_.clear();
    key_index_.reserve(scene_.items.size());
    for (std::size_t i = 0; i < scene_.items.size(); ++i) {
        key_index_.emplace_back(scene_.items[i].key, i);
    }
    std::sort(key_index_.begin(), key_index_.end());
    ghosts_.clear();
    if (!first) {
        for (MatrixItem& old : previous) {
            const auto it =
                std::lower_bound(key_index_.begin(), key_index_.end(), old.key,
                                 [](const auto& p, std::size_t k) { return p.first < k; });
            if (it == key_index_.end() || it->first != old.key) {
                ghosts_.push_back(std::move(old));
            }
        }
        std::sort(ghosts_.begin(), ghosts_.end(),
                  [](const MatrixItem& a, const MatrixItem& b) { return a.key < b.key; });
    }
    focus_ = kMatrixNone;
    if (had_focus) {
        const auto it = std::lower_bound(key_index_.begin(), key_index_.end(), focus_key,
                                         [](const auto& p, std::size_t k) { return p.first < k; });
        if (it != key_index_.end() && it->first == focus_key && scene_.items[it->second].hit) {
            focus_ = it->second;
        }
    }
    hover_ = kMatrixNone;
    tween_.clear_hover();
    start_tween(first);
    scene_ready_ = true;
    rebuild_text();
    invalid_ = true;
}

void MatrixChartRaster::start_tween(bool first) {
    collect_records(records_);
    const ChartAnimationOptions eff = effective_options();
    tween_.set_options(eff);
    const bool animate = eff.enabled && !eff.reduced_motion && !records_.empty();
    if (!first) {
        tween_.update(records_);
        motion_left_ms_ = tween_.remaining_ms();
        return;
    }
    if (!animate) {
        tween_.start(records_, ChartInitialDraw::None);
        motion_left_ms_ = 0.0;
        return;
    }
    const bool bars = scene_.kind == MatrixKind::RangeBar || scene_.kind == MatrixKind::Timeline;
    if (bars) {
        // Grow from the axis; the stagger is capped so a long list still finishes in time.
        ChartAnimationOptions o = eff;
        o.gradually_delay_ms = std::min(eff.gradually_delay_ms,
                                        0.6 * eff.speed_ms / static_cast<double>(records_.size()));
        tween_.set_options(o);
        ChartTweenBaseline base;
        const bool horiz = config_.spec.options.horizontal.value_or(true);
        base.axis = horiz ? ChartGrowAxis::Horizontal : ChartGrowAxis::Vertical;
        base.coord =
            horiz ? (scene_.rtl ? scene_.plot.right() : scene_.plot.x) : scene_.plot.bottom();
        tween_.start(records_, ChartInitialDraw::Grow, base);
        tween_.set_options(eff);
    } else {
        // Pop in: every item starts as a point at its centre, fully transparent, and tweens to its
        // place with the initial-draw duration.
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

ChartRasterUpdate MatrixChartRaster::update() {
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

bool MatrixChartRaster::advance(double dt_ms) {
    if (!scene_ready_ || !tween_.advance(dt_ms)) {
        return false;
    }
    motion_left_ms_ = std::max(0.0, motion_left_ms_ - dt_ms);
    if (motion_left_ms_ <= 0.0) {
        ghosts_.clear();
    }
    invalid_ = true;
    return true;
}

void MatrixChartRaster::set_reduced_motion(bool reduced) {
    host_reduced_motion_ = reduced;
    tween_.set_options(effective_options());
    if (reduced) {
        tween_.finish();
        motion_left_ms_ = 0.0;
        ghosts_.clear();
    }
    invalid_ = true;
}

bool MatrixChartRaster::set_hover_point(path::PointF point) {
    if (!scene_ready_) {
        return false;
    }
    const std::size_t idx = matrix_hit_test(scene_, point);
    if (idx == hover_) {
        return false;
    }
    hover_ = idx;
    if (idx == kMatrixNone) {
        tween_.clear_hover();
    } else {
        const MatrixItem& it = scene_.items[idx];
        emph_key_ = scene_.items[it.primary].key;
        emph_group_ = it.group;
        tween_.set_hover(emph_key_, true);
    }
    invalid_ = true;
    return true;
}

bool MatrixChartRaster::clear_hover() {
    if (hover_ == kMatrixNone) {
        return false;
    }
    hover_ = kMatrixNone;
    tween_.clear_hover();
    invalid_ = true;
    return true;
}

bool MatrixChartRaster::set_focus(std::size_t item) {
    if (!scene_ready_ || item >= scene_.items.size() || !scene_.items[item].hit || item == focus_) {
        return false;
    }
    focus_ = item;
    invalid_ = true;
    return true;
}

std::string MatrixChartRaster::live_text() const {
    return matrix_item_text(scene_, focus_);
}

bool MatrixChartRaster::drill_into(std::size_t node_id) {
    if (config_.spec.kind != MatrixKind::Treemap ||
        !config_.spec.drill.drill(config_.spec.treemap, node_id)) {
        return false;
    }
    rebuild_needed_ = true;
    invalid_ = true;
    return true;
}

bool MatrixChartRaster::drill_up() {
    if (config_.spec.kind != MatrixKind::Treemap || !config_.spec.drill.up()) {
        return false;
    }
    rebuild_needed_ = true;
    invalid_ = true;
    return true;
}

ChartKeyNavResult MatrixChartRaster::key(ChartKey k) {
    ChartKeyNavResult r;
    if (!scene_ready_) {
        return r;
    }
    const auto& items = scene_.items;
    const auto first_hit = [&]() {
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (items[i].hit) {
                return i;
            }
        }
        return kMatrixNone;
    };
    const auto last_hit = [&]() {
        for (std::size_t i = items.size(); i-- > 0;) {
            if (items[i].hit) {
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
        move_to(first_hit());
        break;
    case ChartKey::End:
        move_to(last_hit());
        break;
    case ChartKey::Left:
    case ChartKey::Right:
    case ChartKey::Up:
    case ChartKey::Down: {
        if (focus_ >= items.size()) {
            move_to(first_hit());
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
            const TreemapNode* node = config_.spec.kind == MatrixKind::Treemap
                                          ? treemap_find(config_.spec.treemap, items[focus_].key)
                                          : nullptr;
            if (node != nullptr && !node->children.empty() && k == ChartKey::Enter) {
                r.activated = drill_into(items[focus_].key);
            } else {
                r.activated = true;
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

} // namespace tessera::ui::chart
