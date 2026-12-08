// SPDX-License-Identifier: MIT

#include "chart_polar_internal.hpp"
#include "options_chart_internal.hpp"
#include "polar_chart_internal.hpp"
#include "tessera/ui/chart/chart_overlay.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"
#include "tessera/ui/chart/polar_chart.hpp"

#include <algorithm>
#include <stdexcept>

namespace tessera::ui::chart {
namespace {

std::size_t key_of(const PolarMark& m) noexcept {
    return options_chart_key(m.series, m.index);
}

bool same_record(const ChartTweenRecord& a, const ChartTweenRecord& b) noexcept {
    return a.key == b.key && a.start_angle == b.start_angle && a.end_angle == b.end_angle &&
           a.radius == b.radius && a.rect.x == b.rect.x && a.rect.y == b.rect.y &&
           a.rect.width == b.rect.width && a.rect.height == b.rect.height;
}

} // namespace

PolarChartRaster::PolarChartRaster(path::PathRasterizer& rasterizer, const PolarChartConfig& config)
    : rasterizer_(&rasterizer),
      config_(config),
      tween_(config.spec.options.animations) {
    if (config_.width == 0 || config_.height == 0 || config_.width > kMaxChartRasterWidth ||
        config_.height > kMaxChartRasterHeight ||
        static_cast<std::uint64_t>(config_.width) * config_.height * 4ULL > kMaxChartRasterBytes) {
        throw std::invalid_argument("polar chart raster size is zero or over the budget");
    }
    if (!is_polar_type(config_.spec.type)) {
        throw std::invalid_argument("TESSERA_CHART_TYPE_UNSUPPORTED options: type " +
                                    std::string(chart_type_name(config_.spec.type)) +
                                    " is not a polar chart");
    }
    for (const ChartDiagnostic& d : validate_chart_options(config_.spec)) {
        if (d.severity == ChartDiagnosticSeverity::Error) {
            throw std::invalid_argument(d.code + " " + d.path + ": " + d.message);
        }
    }
    pixels_.resize(static_cast<std::size_t>(config_.width) * config_.height * 4U);
    palette_ = options_chart_palette(config_.spec.options);
}

bool PolarChartRaster::set_spec(const ChartSpec& spec, std::vector<ChartDiagnostic>* out) {
    std::vector<ChartDiagnostic> diagnostics = validate_chart_options(spec);
    const bool ok = is_polar_type(spec.type) && !has_chart_errors(diagnostics);
    if (out != nullptr) {
        *out = std::move(diagnostics);
    }
    if (ok) {
        const bool type_changed = spec.type != config_.spec.type;
        config_.spec = spec;
        palette_ = options_chart_palette(spec.options);
        layout_dirty_ = true;
        invalid_ = true;
        if (type_changed) {
            tween_ready_ = false;
            hover_.reset();
            focus_.reset();
            hidden_.fill(false);
        }
    }
    return ok;
}

void PolarChartRaster::set_reduced_motion(bool reduced) {
    host_reduced_motion_ = reduced;
    ChartAnimationOptions options = config_.spec.options.animations;
    options.reduced_motion = options.reduced_motion || reduced;
    const bool was_active = tween_.is_active();
    tween_.set_options(std::move(options));
    if (was_active && !tween_.is_active()) {
        invalid_ = true;
    }
}

bool PolarChartRaster::advance(double dt_ms) {
    if (!tween_.advance(dt_ms)) {
        return false;
    }
    invalid_ = true;
    return true;
}

std::optional<std::size_t> PolarChartRaster::mark_at(path::PointF point) const noexcept {
    return polar_hit(layout_, layout_.marks, point, 12.0f * scale());
}

void PolarChartRaster::set_emphasis(std::optional<std::size_t> mark) {
    if (mark.has_value() && *mark < layout_.marks.size()) {
        tween_.set_hover(key_of(layout_.marks[*mark]), true);
    } else {
        tween_.clear_hover();
    }
    invalid_ = true;
}

bool PolarChartRaster::set_hover_point(path::PointF point) {
    if (!tween_ready_ || layout_dirty_) {
        return false;
    }
    const std::optional<std::size_t> hit = mark_at(point);
    if (!hit.has_value()) {
        return clear_hover();
    }
    if (hover_ == hit) {
        return false;
    }
    hover_ = hit;
    set_emphasis(hit);
    return true;
}

bool PolarChartRaster::clear_hover() {
    if (!hover_.has_value()) {
        return false;
    }
    hover_.reset();
    set_emphasis(focus_); // keyboard focus keeps its emphasis
    return true;
}

ChartKeyNavResult PolarChartRaster::key(ChartKey k) {
    ChartKeyNavResult result;
    const std::vector<PolarMark>& marks = layout_.marks;
    if (marks.empty() || layout_dirty_) {
        return result;
    }
    result.handled = true;
    if (k == ChartKey::Escape) {
        if (focus_.has_value()) {
            focus_.reset();
            set_emphasis(hover_);
            result.moved = true;
        }
        return result;
    }
    if ((k == ChartKey::Enter || k == ChartKey::Space)) {
        result.activated = focus_.has_value();
        return result;
    }
    const bool radar = layout_.type == ChartType::Radar;
    const std::size_t per = radar ? std::max<std::size_t>(layout_.spokes, 1) : marks.size();
    const auto shown = [&](std::size_t i) { return i < marks.size() && !marks[i].hidden; };
    std::optional<std::size_t> next;
    const auto scan = [&](std::size_t from, int step, std::size_t lo, std::size_t hi) {
        // The first shown mark from `from` (exclusive) in [lo, hi) walking by `step`.
        for (std::ptrdiff_t i = static_cast<std::ptrdiff_t>(from) + step;
             i >= static_cast<std::ptrdiff_t>(lo) && i < static_cast<std::ptrdiff_t>(hi);
             i += step) {
            if (shown(static_cast<std::size_t>(i))) {
                return std::optional<std::size_t>(static_cast<std::size_t>(i));
            }
        }
        return std::optional<std::size_t>{};
    };
    if (!focus_.has_value()) {
        next = scan(static_cast<std::size_t>(-1), 1, 0, marks.size());
        if (shown(0)) {
            next = 0;
        }
    } else {
        const std::size_t f = *focus_;
        const std::size_t row_lo = radar ? (f / per) * per : 0;
        const std::size_t row_hi = radar ? row_lo + per : marks.size();
        switch (k) {
        case ChartKey::Left:
            next = radar ? scan(f, -1, row_lo, row_hi) : scan(f, -1, 0, marks.size());
            break;
        case ChartKey::Right:
            next = radar ? scan(f, 1, row_lo, row_hi) : scan(f, 1, 0, marks.size());
            break;
        case ChartKey::Up:
            next = radar ? scan(f, -static_cast<int>(per), 0, marks.size())
                         : scan(f, -1, 0, marks.size());
            break;
        case ChartKey::Down:
            next = radar ? scan(f, static_cast<int>(per), 0, marks.size())
                         : scan(f, 1, 0, marks.size());
            break;
        case ChartKey::Home:
            next = shown(row_lo) ? std::optional<std::size_t>(row_lo)
                                 : scan(row_lo, 1, row_lo, row_hi);
            break;
        case ChartKey::End:
            next = shown(row_hi - 1) ? std::optional<std::size_t>(row_hi - 1)
                                     : scan(row_hi - 1, -1, row_lo, row_hi);
            break;
        default:
            break;
        }
    }
    if (next.has_value() && next != focus_) {
        focus_ = next;
        set_emphasis(focus_);
        result.moved = true;
    }
    return result;
}

std::string PolarChartRaster::live_text() const {
    return focus_.has_value() ? polar_mark_label(config_.spec, layout_, *focus_) : std::string{};
}

std::vector<ChartKeyNavChild> PolarChartRaster::children(std::size_t max) const {
    std::vector<ChartKeyNavChild> out;
    const std::size_t n = layout_.marks.size();
    if (n == 0 || max == 0) {
        return out;
    }
    const std::size_t center = focus_.value_or(0);
    const std::size_t count = std::min(max, n);
    const std::size_t first = std::min(center > count / 2 ? center - count / 2 : 0, n - count);
    for (std::size_t i = first; i < first + count; ++i) {
        const PolarMark& m = layout_.marks[i];
        ChartKeyNavChild child;
        child.point = {m.series, m.index};
        child.label = polar_mark_label(config_.spec, layout_, i);
        child.bounds = polar_mark_bounds(layout_, m);
        child.focused = focus_ == i;
        out.push_back(std::move(child));
    }
    return out;
}

std::optional<std::size_t> PolarChartRaster::legend_hit(path::PointF p) const noexcept {
    for (const ChartLegendHit& hit : text_.legend_hits) {
        if (p.x >= hit.rect.x && p.x <= hit.rect.right() && p.y >= hit.rect.y &&
            p.y <= hit.rect.bottom()) {
            return hit.series;
        }
    }
    return std::nullopt;
}

bool PolarChartRaster::toggle_hidden(std::size_t item) {
    if (config_.spec.type == ChartType::Gauge || item >= polar_item_count(config_.spec) ||
        item >= hidden_.size()) {
        return false;
    }
    hidden_[item] = !hidden_[item];
    layout_dirty_ = true;
    invalid_ = true;
    if (focus_.has_value()) {
        focus_.reset();
        tween_.clear_hover();
    }
    hover_.reset();
    return true;
}

ChartTooltip PolarChartRaster::tooltip() const {
    if (!config_.spec.options.tooltip.enabled) {
        return {};
    }
    const std::optional<std::size_t> at = hover_.has_value() ? hover_ : focus_;
    return at.has_value() ? polar_tooltip(config_.spec, layout_, *at, palette_) : ChartTooltip{};
}

void PolarChartRaster::rebuild() {
    const bool has_text = config_.text.backend != nullptr;
    hidden_count_ = polar_item_count(config_.spec);
    text_ = {};
    legend_shapes_.clear();
    if (has_text) {
        text_ = detail::polar_text_layout(config_.spec, palette_, config_.text, config_.width,
                                          config_.height, hidden_span());
        legend_shapes_ = detail::polar_legend_shapes(
            text_, detail::text_palette(config_.spec.options, palette_).muted, scale());
    }
    PolarLayoutParams params;
    const float inset = kOptionsChartInset * scale();
    params.plot =
        text_.plot.width > 0.0f
            ? text_.plot
            : rendering::rhi::Rect{inset, inset, static_cast<float>(config_.width) - 2.0f * inset,
                                   static_cast<float>(config_.height) - 2.0f * inset};
    const detail::PolarPads pads = detail::polar_pads(config_.spec, config_.text);
    params.pad_x = pads.x;
    params.pad_y = pads.y;
    params.hidden = hidden_span();
    params.scale = scale();
    layout_ = layout_polar(config_.spec, params);
    labels_ = detail::polar_label_runs(config_.spec, palette_, config_.text, layout_);
    overlay_scene_.plot = layout_.plot;
    if (focus_.has_value() && *focus_ >= layout_.marks.size()) {
        focus_.reset();
    }
    if (hover_.has_value() && *hover_ >= layout_.marks.size()) {
        hover_.reset();
    }
}

void PolarChartRaster::sync_tween() {
    ChartAnimationOptions options = config_.spec.options.animations;
    options.reduced_motion = options.reduced_motion || host_reduced_motion_;
    tween_.set_options(std::move(options));
    const std::vector<ChartTweenRecord> records = polar_records(layout_);
    const ChartTweenBaseline baseline = polar_baseline(layout_);
    if (!tween_ready_) {
        tween_.start(records, ChartInitialDraw::Grow, baseline);
    } else if (tween_.is_active() || !std::ranges::equal(tween_.records(), records, same_record)) {
        tween_.update(records, baseline);
    }
    tween_ready_ = true;
}

void PolarChartRaster::draw_text() {
    const std::span<std::uint8_t> image(pixels_.data(), pixels_.size());
    const path::RasterTarget target{image, config_.width, config_.height, config_.width * 4U};
    if (!legend_shapes_.empty()) {
        text_failed_ = !rasterizer_->rasterize(legend_shapes_, target).has_value();
    }
    draw_chart_text(*config_.text.backend, text_.runs, image, config_.width, config_.height);
    if (!tween_.is_active()) {
        draw_chart_text(*config_.text.backend, labels_, image, config_.width, config_.height);
    }
}

void PolarChartRaster::draw_overlay() {
    const ChartTooltip tip = tooltip();
    if (!tip.visible || config_.text.backend == nullptr) {
        return;
    }
    ChartOverlayModel model;
    model.tooltip = tip;
    const ChartOverlayDraw draw = build_chart_overlay(config_.spec, overlay_scene_, model,
                                                      config_.text, config_.width, config_.height);
    const std::span<std::uint8_t> image(pixels_.data(), pixels_.size());
    const path::RasterTarget target{image, config_.width, config_.height, config_.width * 4U};
    if (!draw.shapes.empty()) {
        text_failed_ = text_failed_ || !rasterizer_->rasterize(draw.shapes, target).has_value();
    }
    draw_chart_text(*config_.text.backend, draw.runs, image, config_.width, config_.height);
}

ChartRasterUpdate PolarChartRaster::update() {
    ChartRasterUpdate result;
    if (!invalid_ && rendered_) {
        return result;
    }
    if (layout_dirty_) {
        rebuild();
        sync_tween();
        layout_dirty_ = false;
    }
    // A running tween draws its own marks; an idle one without emphasis draws the final layout,
    // which is what makes the last frame bit-identical to a chart that never animated.
    const bool dynamic = tween_.is_active() || tween_.has_emphasis();
    if (dynamic) {
        apply_polar_records(layout_, tween_.records(), animated_);
    }
    build_polar_shapes(shapes_, config_.spec, palette_, layout_,
                       dynamic ? std::span<const PolarMark>(animated_)
                               : std::span<const PolarMark>(layout_.marks),
                       focus_, scale());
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
    text_failed_ = false;
    if (shapes_.size() > 0) {
        const path::RasterTarget target{std::span<std::uint8_t>(pixels_.data(), pixels_.size()),
                                        config_.width, config_.height, config_.width * 4U};
        result.failed = !rasterizer_->rasterize(shapes_.shapes(), target).has_value();
    }
    if (!result.failed && config_.text.backend != nullptr) {
        draw_text();
        draw_overlay();
        result.failed = text_failed_;
    }
    rendered_ = !result.failed;
    invalid_ = result.failed;
    return result;
}

} // namespace tessera::ui::chart
