// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_layout_probe.hpp"
#include "tessera/ui/chart/chart_overlay.hpp"
#include "tessera/ui/chart/options_chart.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"

#include <algorithm>
#include <format>
#include <stdexcept>
#include <utility>

namespace tessera::ui::chart {
namespace {

bool drawable_type(ChartType type) noexcept {
    return type == ChartType::Bar || type == ChartType::Scatter || type == ChartType::Bubble ||
           type == ChartType::Line || type == ChartType::Area;
}

// The first reason the spec cannot be drawn by this raster, or empty.
std::string refusal(const ChartSpec& spec, const std::vector<ChartDiagnostic>& diagnostics) {
    if (!drawable_type(spec.type)) {
        return std::format("TESSERA_CHART_TYPE_UNSUPPORTED options: type {} is drawn by its own "
                           "ChartSurface factory",
                           chart_type_name(spec.type));
    }
    for (const ChartDiagnostic& d : diagnostics) {
        if (d.severity == ChartDiagnosticSeverity::Error) {
            return d.code + " " + d.path + ": " + d.message;
        }
    }
    return {};
}

bool same_record(const ChartTweenRecord& a, const ChartTweenRecord& b) noexcept {
    return a.key == b.key && a.rect.x == b.rect.x && a.rect.y == b.rect.y &&
           a.rect.width == b.rect.width && a.rect.height == b.rect.height &&
           a.center.x == b.center.x && a.center.y == b.center.y && a.radius == b.radius &&
           a.opacity == b.opacity;
}

bool same_records(std::span<const ChartTweenRecord> a, std::span<const ChartTweenRecord> b) {
    return std::ranges::equal(a, b, same_record);
}

} // namespace

OptionsChartRaster::OptionsChartRaster(path::PathRasterizer& rasterizer,
                                       const OptionsChartConfig& config)
    : rasterizer_(&rasterizer),
      config_(config) {
    if (config_.width == 0 || config_.height == 0 || config_.width > kMaxChartRasterWidth ||
        config_.height > kMaxChartRasterHeight ||
        static_cast<std::uint64_t>(config_.width) * config_.height * 4ULL > kMaxChartRasterBytes) {
        throw std::invalid_argument("options chart raster size is zero or over the budget");
    }
    if (const std::string why = refusal(config_.spec, validate_chart_options(config_.spec));
        !why.empty()) {
        throw std::invalid_argument(why);
    }
    pixels_.resize(static_cast<std::size_t>(config_.width) * config_.height * 4U);
}

bool OptionsChartRaster::set_spec(const ChartSpec& spec, std::vector<ChartDiagnostic>* out) {
    std::vector<ChartDiagnostic> diagnostics = validate_chart_options(spec);
    const bool ok = refusal(spec, diagnostics).empty();
    if (out != nullptr) {
        *out = std::move(diagnostics);
    }
    if (ok) {
        config_.spec = spec;
        invalid_ = true;
        spec_changed_ = true;
    }
    return ok;
}

void OptionsChartRaster::set_reduced_motion(bool reduced) {
    host_reduced_motion_ = reduced;
    ChartAnimationOptions options = config_.spec.options.animations;
    options.reduced_motion = options.reduced_motion || reduced;
    const bool was_active = tween_.is_active();
    tween_.set_options(std::move(options));
    if (was_active && !tween_.is_active()) {
        invalid_ = true; // snapped to the end state: redraw it
    }
}

bool OptionsChartRaster::advance(double dt_ms) {
    if (!tween_.advance(dt_ms)) {
        return false;
    }
    invalid_ = true;
    return true;
}

bool OptionsChartRaster::set_hover_point(path::PointF point) {
    if (!scene_ready_ || spec_changed_) {
        return false; // no marks of this spec to probe yet
    }
    std::optional<std::size_t> key;
    if (config_.spec.type == ChartType::Bar) {
        if (const auto hit = probe_bar(scene_.bars, point)) {
            key = options_chart_key(options_chart_series_id(config_.spec, hit->series),
                                    hit->category);
        }
    } else if (const auto hit = probe_scatter(scene_.marks, point)) {
        key =
            options_chart_key(options_chart_series_id(config_.spec, scene_.mark_series[hit->index]),
                              scene_.marks[hit->index].index);
    }
    if (!key.has_value()) {
        return clear_hover();
    }
    if (hover_key_ == key) {
        return false;
    }
    hover_key_ = key;
    tween_.set_hover(*key, true);
    invalid_ = true;
    return true;
}

bool OptionsChartRaster::clear_hover() {
    if (!hover_key_.has_value()) {
        return false;
    }
    hover_key_.reset();
    tween_.clear_hover();
    invalid_ = true;
    return true;
}

// Legend swatches, then the text over the marks: titles, axis labels, legend names and, once the
// tween has settled, the data labels (their anchors are the final geometry).
void OptionsChartRaster::draw_text() {
    text_failed_ = false;
    const path::RasterTarget target{std::span<std::uint8_t>(pixels_.data(), pixels_.size()),
                                    config_.width, config_.height, config_.width * 4U};
    if (!scene_.overlay.empty()) {
        text_failed_ = !rasterizer_->rasterize(scene_.overlay, target).has_value();
    }
    const std::span<std::uint8_t> image(pixels_.data(), pixels_.size());
    draw_chart_text(*config_.text.backend, scene_.text.runs, image, config_.width, config_.height);
    if (!tween_.is_active()) {
        draw_chart_text(*config_.text.backend, scene_.data_labels, image, config_.width,
                        config_.height);
    }
}

bool OptionsChartRaster::set_overlay(const ChartOverlayModel& model) {
    if (same_chart_overlay(overlay_, model)) {
        return false;
    }
    overlay_ = model;
    invalid_ = true;
    return true;
}

// Over everything else: the crosshair, markers, brush, tooltip and the reset button.
void OptionsChartRaster::draw_overlay() {
    const ChartOverlayDraw draw = build_chart_overlay(config_.spec, scene_, overlay_, config_.text,
                                                      config_.width, config_.height);
    if (draw.empty()) {
        return;
    }
    const path::RasterTarget target{std::span<std::uint8_t>(pixels_.data(), pixels_.size()),
                                    config_.width, config_.height, config_.width * 4U};
    if (!draw.shapes.empty()) {
        text_failed_ = text_failed_ || !rasterizer_->rasterize(draw.shapes, target).has_value();
    }
    if (config_.text.backend != nullptr && !draw.runs.empty()) {
        draw_chart_text(*config_.text.backend, draw.runs,
                        std::span<std::uint8_t>(pixels_.data(), pixels_.size()), config_.width,
                        config_.height);
    }
}

ChartRasterUpdate OptionsChartRaster::update() {
    ChartRasterUpdate result;
    if (!invalid_ && rendered_) {
        return result;
    }
    if (spec_changed_ || !scene_ready_) {
        const bool type_changed = scene_ready_ && scene_type_ != config_.spec.type;
        scene_ =
            build_options_chart_scene(config_.spec, config_.width, config_.height,
                                      config_.text.backend != nullptr ? &config_.text : nullptr);
        scene_type_ = config_.spec.type;
        ChartAnimationOptions options = config_.spec.options.animations;
        options.reduced_motion = options.reduced_motion || host_reduced_motion_;
        tween_.set_options(std::move(options));
        std::vector<ChartTweenRecord> records = options_chart_records(scene_);
        for (ChartTweenRecord& r : records) { // keyed by series identity, not by slot
            r.key = options_chart_key(
                options_chart_series_id(config_.spec, r.key / kOptionsChartKeyStride),
                r.key % kOptionsChartKeyStride);
        }
        const ChartTweenBaseline baseline = options_chart_baseline(scene_);
        if (!scene_ready_ || type_changed) {
            tween_.start(records, ChartInitialDraw::Grow, baseline);
        } else if (tween_.is_active() || !same_records(tween_.records(), records)) {
            tween_.update(records, baseline);
        }
        scene_ready_ = true;
        spec_changed_ = false;
    }
    // A running tween draws its own records; an idle one draws the final scene itself, which is
    // what makes the last frame bit-identical to a chart that never animated.
    // A held hover emphasis is drawn from the records too, though the tween is idle.
    const bool dynamic = tween_.is_active() || tween_.has_emphasis();
    std::vector<path::PathShape> animated;
    if (dynamic) {
        animated = options_chart_animated_shapes(config_.spec, scene_, tween_.records());
    }
    const std::vector<path::PathShape>& shapes = dynamic ? animated : scene_.shapes;
    const path::Rgba8 bg = config_.background;
    for (std::size_t i = 0; i + 3 < pixels_.size(); i += 4) {
        pixels_[i] = bg.r;
        pixels_[i + 1] = bg.g;
        pixels_[i + 2] = bg.b;
        pixels_[i + 3] = bg.a;
    }
    result.changed = true;
    result.full = true;
    result.band_count = 1;
    result.bands[0] = ChartColumnBand{0, config_.width};
    if (!shapes.empty()) {
        const path::RasterTarget target{std::span<std::uint8_t>(pixels_.data(), pixels_.size()),
                                        config_.width, config_.height, config_.width * 4U};
        result.failed = !rasterizer_->rasterize(shapes, target).has_value();
    }
    if (!result.failed && config_.text.backend != nullptr) {
        draw_text();
        result.failed = text_failed_;
    }
    if (!result.failed) {
        text_failed_ = false;
        draw_overlay();
        result.failed = text_failed_;
    }
    rendered_ = !result.failed;
    invalid_ = result.failed;
    return result;
}

} // namespace tessera::ui::chart
