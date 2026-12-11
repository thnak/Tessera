// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_sankey_text.hpp"
#include "tessera/ui/chart/chart_shape.hpp"
#include "tessera/ui/chart/sankey_chart.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::ui::chart {
namespace {

float clamp_unit(float v, float fallback) {
    return std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : fallback;
}

bool same_hit(SankeyHit a, SankeyHit b) noexcept {
    return a.kind == b.kind && (a.kind == SankeyHit::Kind::None || a.index == b.index);
}

bool inside(const rendering::rhi::Rect& r, float x, float y) noexcept {
    return x >= r.x && x <= r.right() && y >= r.y && y <= r.bottom();
}

} // namespace

SankeyChartRaster::SankeyChartRaster(path::PathRasterizer& rasterizer,
                                     const SankeyChartConfig& config)
    : config_(config),
      raster_(rasterizer, config.width, config.height, config.background) {
    apply_motion();
    relayout();
    tween_.set_target(layout_);
}

bool SankeyChartRaster::set_spec(const SankeySpec& spec,
                                 std::vector<ChartDiagnostic>* diagnostics) {
    if (diagnostics != nullptr) {
        *diagnostics = validate_sankey_spec(spec);
    }
    config_.spec = spec;
    hover_ = SankeyHit{};
    apply_motion();
    relayout();
    retarget();
    return true;
}

void SankeyChartRaster::relayout() {
    const SankeyChartOptions& o = config_.spec.options;
    SankeyOptions layout_options;
    layout_options.width = static_cast<float>(config_.width);
    layout_options.height = static_cast<float>(config_.height);
    const float node_width =
        std::isfinite(o.node_width) && o.node_width > 0.0f ? o.node_width : 16.0f;
    const float padding =
        std::isfinite(o.node_padding) && o.node_padding >= 0.0f ? o.node_padding : 8.0f;
    layout_options.node_width = node_width * scale();
    layout_options.node_padding = padding * scale();
    layout_options.align = o.align;
    layout_options.loop_back_edges = o.loop_back_edges;
    layout_ = layout_sankey(config_.spec.data, layout_options);
}

// Points the tween at the layout with the current hover dimming, or at once without animation.
void SankeyChartRaster::retarget() {
    if (hover_.kind == SankeyHit::Kind::None) {
        tween_.set_target(layout_);
    } else {
        const SankeyHighlight highlight =
            sankey_highlight(layout_, hover_, clamp_unit(config_.spec.options.hover_dim, 0.25f));
        tween_.set_target(layout_, &highlight);
    }
    if (!config_.spec.options.animations.enabled) {
        tween_.finish();
    }
    dirty_ = true;
}

void SankeyChartRaster::apply_motion() {
    ChartAnimationOptions motion = config_.spec.options.animations;
    motion.reduced_motion = motion.reduced_motion || host_reduced_motion_;
    tween_.set_options(motion);
}

void SankeyChartRaster::set_reduced_motion(bool reduced) {
    host_reduced_motion_ = reduced;
    apply_motion();
    if (reduced && tween_.is_active()) {
        tween_.finish();
        dirty_ = true;
    }
}

bool SankeyChartRaster::advance(double dt_ms) {
    if (!tween_.is_active() || !(dt_ms > 0.0)) {
        return false;
    }
    const bool moved = tween_.advance(dt_ms);
    dirty_ = dirty_ || moved;
    return moved;
}

bool SankeyChartRaster::set_hover_point(path::PointF point) {
    const SankeyHit hit = sankey_hit_test(layout_, point);
    if (same_hit(hit, hover_)) {
        // The readout follows the pointer over one item.
        const bool moved = hit.kind != SankeyHit::Kind::None && config_.spec.options.tooltip &&
                           config_.text.backend != nullptr &&
                           (point.x != hover_point_.x || point.y != hover_point_.y);
        hover_point_ = point;
        dirty_ = dirty_ || moved;
        return moved;
    }
    hover_ = hit;
    hover_point_ = point;
    retarget();
    return true;
}

bool SankeyChartRaster::clear_hover() {
    if (hover_.kind == SankeyHit::Kind::None) {
        return false;
    }
    hover_ = SankeyHit{};
    retarget();
    return true;
}

std::vector<std::string> SankeyChartRaster::tooltip_lines() const {
    if (!config_.spec.options.tooltip) {
        return {};
    }
    return sankey_tooltip_lines(layout_, hover_, config_.spec.options.value_format);
}

ChartRasterUpdate SankeyChartRaster::update() {
    if (!dirty_) {
        return {};
    }
    const SankeyChartOptions& o = config_.spec.options;
    const ChartTextPalette palette = companion_text_palette(o.dark);
    scene_ = tween_.scene();
    runs_.clear();
    const ChartTextBackend* backend = config_.text.backend;
    if (backend != nullptr && o.labels) {
        SankeyTextOptions text;
        text.width = static_cast<float>(config_.width);
        text.font_size = 11.0f * scale();
        text.gap = 6.0f * scale();
        text.show_values = o.show_values;
        text.value_format = o.value_format;
        runs_ = sankey_text_runs(layout_, text, config_.text, palette);
    }
    CompanionTooltip tip;
    if (backend != nullptr) {
        const std::vector<std::string> lines = tooltip_lines();
        tip = layout_companion_tooltip(lines, hover_point_,
                                       rendering::rhi::Rect{0.0f, 0.0f,
                                                            static_cast<float>(config_.width),
                                                            static_cast<float>(config_.height)},
                                       config_.text, palette, o.dark);
    }
    if (tip.visible) {
        // A label under the readout would show through its translucent box.
        std::erase_if(runs_, [&](const ChartTextRun& r) { return inside(tip.box, r.x, r.y); });
    }
    SankeyDrawOptions draw;
    draw.link_opacity = clamp_unit(o.link_opacity, 0.5f);
    draw.gradient = o.gradient;
    ChartRasterUpdate result = raster_.draw(scene_, draw, ChartTextOverlay{backend, runs_});
    if (tip.visible && !result.failed) {
        tip_shapes_.resize(1);
        path::PathShape& box = tip_shapes_[0];
        box.path.segments.clear();
        append_rounded_rect(box.path, tip.box, clamp_corner_radii(tip.box, {4, 4, 4, 4}));
        box.paint.fill = tip.background;
        box.paint.stroke = path::StrokeStyle{tip.border, 1.0f};
        result.failed = raster_.draw_over(tip_shapes_, ChartTextOverlay{backend, tip.runs}).failed;
    }
    dirty_ = result.failed; // a refused draw is retried on the next update()
    return result;
}

} // namespace tessera::ui::chart
