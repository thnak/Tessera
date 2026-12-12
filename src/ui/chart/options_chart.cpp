// SPDX-License-Identifier: MIT

#include "options_chart_composed.hpp"
#include "options_chart_incremental.hpp"
#include "options_chart_internal.hpp"
#include "tessera/ui/chart/chart_annotation_layout.hpp"
#include "tessera/ui/chart/chart_layout_probe.hpp"
#include "tessera/ui/chart/chart_overlay.hpp"
#include "tessera/ui/chart/options_chart.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"

#include <algorithm>
#include <cmath>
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

// The width rules match against: the raster's width in logical pixels.
double logical_width(const OptionsChartConfig& config) noexcept {
    const float scale = config.text.scale > 0.0f ? config.text.scale : 1.0f;
    return static_cast<double>(config.width) / static_cast<double>(scale);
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

struct OptionsChartRaster::IncrementalState {
    detail::SpecExtents extents;
    std::size_t shapes_tail = 0;
    std::optional<ChartAppendEffect> pending;
    std::optional<ChartAppend> pending_append;
    bool extents_valid = false;
};

OptionsChartRaster::~OptionsChartRaster() = default;

void OptionsChartRaster::note_pending_append(const ChartAppend& append,
                                             const ChartAppendEffect& effect) {
    if (incremental_) {
        incremental_->pending = effect;
        incremental_->pending_append = append;
    }
}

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
    authored_ = config_.spec;
    config_.spec = resolve_chart_responsive(authored_, logical_width(config_));
    incremental_ = std::make_unique<IncrementalState>();
    pixels_.resize(static_cast<std::size_t>(config_.width) * config_.height * 4U);
}

bool OptionsChartRaster::set_spec(const ChartSpec& spec, std::vector<ChartDiagnostic>* out) {
    return replace_spec(spec, true, out);
}

bool OptionsChartRaster::replace_spec(ChartSpec spec, bool animate,
                                      std::vector<ChartDiagnostic>* out) {
    std::vector<ChartDiagnostic> diagnostics = validate_chart_options(spec);
    const bool ok = refusal(spec, diagnostics).empty();
    if (out != nullptr) {
        *out = std::move(diagnostics);
    }
    if (ok) {
        config_.spec = resolve_chart_responsive(spec, logical_width(config_));
        authored_ = std::move(spec);
        invalid_ = true;
        spec_changed_ = true;
        snap_next_ = !animate;
        last_append_incremental_ = false;
        if (incremental_) {
            incremental_->extents_valid = false;
            incremental_->pending.reset();
        }
    }
    return ok;
}

void OptionsChartRaster::set_reduced_motion(bool reduced) {
    host_reduced_motion_ = reduced;
    ChartAnimationOptions options = config_.spec.options.animations;
    options.reduced_motion = options.reduced_motion || reduced;
    const bool was_active = tween_.is_active() || axis_tween_.active();
    if (host_reduced_motion_ || options.reduced_motion) {
        axis_tween_.finish();
    }
    tween_.set_options(std::move(options));
    if (was_active && !animating()) {
        invalid_ = true; // snapped to the end state: redraw it
    }
}

bool OptionsChartRaster::advance(double dt_ms) {
    bool changed = tween_.advance(dt_ms);
    changed = axis_tween_.advance(dt_ms) || changed;
    changed = advance_highlight(dt_ms) || changed;
    if (loading_animates() && dt_ms > 0.0 && std::isfinite(dt_ms)) {
        loading_phase_ms_ =
            std::fmod(loading_phase_ms_ + dt_ms, config_.spec.options.loading.period_ms);
        changed = true;
    }
    if (changed) {
        invalid_ = true;
    }
    return changed;
}

bool OptionsChartRaster::set_hover_point(path::PointF point) {
    if (!scene_ready_ || spec_changed_) {
        return false; // no marks of this spec to probe yet
    }
    const std::optional<std::size_t> key = key_at(point);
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

// The ThorVG CPU backend draws onto a straight-alpha target but reads the buffer as premultiplied
// and un-premultiplies all of it after every pass (thorvg_path_rasterizer.cpp), so pixels an
// earlier pass left translucent come out brighter after the next one (a translucent area, then the
// legend swatches). A composed chart premultiplies the buffer first, so the second pass restores
// it. The original builders keep their bytes (their goldens are bit-exact); the root fix belongs to
// the rasterizer.
void OptionsChartRaster::premultiply_for_next_pass() {
    if (!scene_.composed || rasterizer_->backend_name() != "thorvg-cpu") {
        return;
    }
    for (std::size_t i = 0; i + 3 < pixels_.size(); i += 4) {
        const unsigned a = pixels_[i + 3];
        if (a != 0U && a != 255U) {
            for (std::size_t c = 0; c < 3; ++c) {
                pixels_[i + c] = static_cast<std::uint8_t>((pixels_[i + c] * a + 127U) / 255U);
            }
        }
    }
}

// Legend swatches, then the text over the marks: titles, axis labels, legend names and, once the
// tween has settled, the data labels (their anchors are the final geometry).
void OptionsChartRaster::draw_text() {
    text_failed_ = false;
    if (!single_pass() && !scene_.overlay.empty()) {
        // The legend swatches, in their own pass (the first pass has no translucent content).
        if (scene_.composed) {
            premultiply_for_next_pass();
        }
        const path::RasterTarget target{std::span<std::uint8_t>(pixels_.data(), pixels_.size()),
                                        config_.width, config_.height, config_.width * 4U};
        text_failed_ = !rasterizer_->rasterize(scene_.overlay, target).has_value();
    }
    const std::span<std::uint8_t> image(pixels_.data(), pixels_.size());
    // A rescaling axis moves its tick labels with the gridlines.
    const std::vector<ChartTextRun>& runs = axis_tween_.active() ? moved_runs_ : scene_.text.runs;
    draw_chart_text(*config_.text.backend, runs, image, config_.width, config_.height);
    draw_chart_text(*config_.text.backend, scene_.annotations.runs, image, config_.width,
                    config_.height);
    if (!tween_.is_active() && !axis_tween_.active()) {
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
        premultiply_for_next_pass();
        text_failed_ = text_failed_ || !rasterizer_->rasterize(draw.shapes, target).has_value();
    }
    if (config_.text.backend != nullptr && !draw.runs.empty()) {
        draw_chart_text(*config_.text.backend, draw.runs,
                        std::span<std::uint8_t>(pixels_.data(), pixels_.size()), config_.width,
                        config_.height);
    }
}

// The scene, the tween's records and the empty state follow the spec; run when the spec changed.
void OptionsChartRaster::rebuild_scene() {
    ChartAnimationOptions options = config_.spec.options.animations;
    options.reduced_motion = options.reduced_motion || host_reduced_motion_;
    tween_.set_options(std::move(options));
    state_ = chart_empty_state(config_.spec);
    spec_changed_ = false;
    if (state_ != ChartEmptyState::None) {
        // No marks to tween: the frame is the message (and the skeleton). Leaving it for real data
        // starts the initial draw again.
        scene_ = OptionsChartScene{};
        tween_.start({}, ChartInitialDraw::None);
        hover_key_.reset();
        scene_type_ = config_.spec.type;
        scene_ready_ = true;
        was_empty_ = true;
        snap_next_ = false;
        if (incremental_) {
            incremental_->shapes_tail = 0;
            incremental_->extents_valid = false;
        }
        return;
    }
    const bool type_changed = scene_ready_ && scene_type_ != config_.spec.type;
    const std::vector<ChartAxis> previous_axes = std::move(scene_.axes);
    // The incremental append: the held scene refills in place (same plot, domain, keys) when a
    // pending append stayed inside the held extents and this build is not the initial draw, the
    // type change or a text re-layout. The annotation/text overlays keep their built geometry;
    // an append cannot move them (annotations gate the refill below... see rebuild_scene's
    // refill guard). The tween then continues from the refilled records exactly as after a
    // rebuild, so the animation is bit-identical either way.
    bool refilled = false;
    bool keeps = false;
    if (incremental_ && incremental_->pending.has_value() &&
        incremental_->pending_append.has_value()) {
        keeps = detail::append_keeps_extents(incremental_->extents, config_.spec,
                                             *incremental_->pending_append, *incremental_->pending,
                                             scene_);
    }
    if (incremental_ && incremental_->pending.has_value() &&
        incremental_->pending_append.has_value() && scene_ready_ && !type_changed && !was_empty_ &&
        config_.text.backend == nullptr && !scene_.composed &&
        config_.spec.options.annotations.empty() && incremental_->extents_valid && keeps) {
        const ChartAppendEffect effect = *incremental_->pending;
        const ChartAppend append = *incremental_->pending_append;
        const OptionsChartPalette pal = options_chart_palette(config_.spec.options);
        const bool into =
            detail::append_into_scene(scene_, config_.spec, pal, append, effect,
                                      incremental_->shapes_tail, incremental_->extents.categories);

        if (into) {
            refilled = true;
            detail::fold_append_extents(incremental_->extents, config_.spec, append, effect);
            scene_.categories = incremental_->extents.categories;
        }
    }
    if (incremental_) {
        incremental_->pending.reset();
        incremental_->pending_append.reset();
    }
    last_append_incremental_ = refilled;
    if (!refilled) {
        scene_ =
            build_options_chart_scene(config_.spec, config_.width, config_.height,
                                      config_.text.backend != nullptr ? &config_.text : nullptr);
        if (incremental_) {
            incremental_->shapes_tail = scene_.static_shapes;
            incremental_->extents = detail::spec_extents(config_.spec);
            incremental_->extents_valid = true;
        }
    }
    scene_type_ = config_.spec.type;
    std::vector<ChartTweenRecord> records = scene_.composed
                                                ? detail::composed_records(config_.spec, scene_)
                                                : options_chart_records(scene_);
    for (ChartTweenRecord& r : records) { // keyed by series identity, not by slot
        r.key =
            options_chart_key(options_chart_series_id(config_.spec, r.key / kOptionsChartKeyStride),
                              r.key % kOptionsChartKeyStride);
    }
    const ChartTweenBaseline baseline = options_chart_baseline(scene_);
    if (!scene_ready_ || type_changed || was_empty_) {
        const bool line = !scene_.composed && (config_.spec.type == ChartType::Line ||
                                               config_.spec.type == ChartType::Area);
        tween_.start(records, line ? ChartInitialDraw::LineDraw : ChartInitialDraw::Grow, baseline);
    } else if (tween_.is_active() || !same_records(tween_.records(), records)) {
        tween_.update(records, baseline);
    }
    if (scene_.composed && scene_ready_ && !type_changed && !was_empty_) {
        ChartAnimationOptions axis_options = config_.spec.options.animations;
        axis_options.reduced_motion = axis_options.reduced_motion || host_reduced_motion_;
        axis_tween_.begin(previous_axes, scene_.axes, axis_options);
        if (snap_next_) {
            axis_tween_.finish();
        }
    } else {
        axis_tween_.finish();
    }
    if (snap_next_) {
        tween_.finish();
        snap_next_ = false;
    }
    was_empty_ = false;
    scene_ready_ = true;
}

bool OptionsChartRaster::single_pass() const noexcept {
    return state_ == ChartEmptyState::None &&
           (config_.spec.type == ChartType::Area || !config_.spec.options.annotations.empty());
}

OptionsChartStateView OptionsChartRaster::state_view() const {
    OptionsChartStateView view;
    view.selected = selection_.keys();
    view.highlight_id = highlight_id_;
    view.highlight = highlight_value_;
    return view;
}

ChartRasterUpdate OptionsChartRaster::update() {
    ChartRasterUpdate result;
    if (!invalid_ && rendered_) {
        return result;
    }
    if (spec_changed_ || !scene_ready_) {
        rebuild_scene();
    }
    // A running tween draws its own records; an idle one draws the final scene itself, which is
    // what makes the last frame bit-identical to a chart that never animated. A held hover
    // emphasis, a selection and a series highlight are drawn from the records too.
    const bool dynamic = state_ == ChartEmptyState::None &&
                         (tween_.is_active() || tween_.has_emphasis() || axis_tween_.active() ||
                          !selection_.empty() || highlight_value_ > 0.0f);
    std::vector<path::PathShape> animated;
    detail::EmptyStateDraw empty;
    if (state_ != ChartEmptyState::None) {
        const bool loading = state_ == ChartEmptyState::Loading;
        const float pulse = chart_loading_pulse(
            loading_phase_ms_, config_.spec.options.loading.period_ms, !loading_animates());
        empty = detail::build_empty_state(config_.spec, config_.width, config_.height,
                                          config_.text.backend != nullptr ? &config_.text : nullptr,
                                          loading, pulse);
        animated = std::move(empty.shapes);
    } else if (dynamic) {
        const bool line = !scene_.composed && (config_.spec.type == ChartType::Line ||
                                               config_.spec.type == ChartType::Area);
        animated =
            line ? options_chart_line_shapes(config_.spec, scene_, tween_.records(),
                                             tween_.line_progress(), state_view())
                 : options_chart_animated_shapes(
                       config_.spec, scene_, tween_.records(), state_view(),
                       axis_tween_.active() ? axis_tween_.current() : std::span<const ChartAxis>{});
        if (axis_tween_.active()) {
            moved_runs_ = detail::composed_moved_runs(scene_, axis_tween_.current());
        }
    }
    const std::vector<path::PathShape>& base_shapes =
        (dynamic || state_ != ChartEmptyState::None) ? animated : scene_.shapes;
    // One rasterize call for everything vector when the chart has translucent content: the ThorVG
    // target is straight alpha, so a second call over translucent pixels (an area fill, a band)
    // would un-premultiply them again and corrupt their colour. Marks, then the annotation rules,
    // then the legend swatches. Charts without that keep the swatches in their own pass, as before,
    // so their pixels (and goldens) do not change.
    std::vector<path::PathShape> merged;
    if (single_pass() && (!scene_.annotations.over.empty() || !scene_.overlay.empty())) {
        merged.reserve(base_shapes.size() + scene_.annotations.over.size() + scene_.overlay.size());
        merged.assign(base_shapes.begin(), base_shapes.end());
        merged.insert(merged.end(), scene_.annotations.over.begin(), scene_.annotations.over.end());
        merged.insert(merged.end(), scene_.overlay.begin(), scene_.overlay.end());
    }
    const std::vector<path::PathShape>& shapes = merged.empty() ? base_shapes : merged;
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
    const path::RasterTarget target{std::span<std::uint8_t>(pixels_.data(), pixels_.size()),
                                    config_.width, config_.height, config_.width * 4U};
    if (!shapes.empty()) {
        result.failed = !rasterizer_->rasterize(shapes, target).has_value();
    }
    if (!result.failed && !scene_.annotations.images.empty()) {
        draw_chart_annotation_images(std::span<std::uint8_t>(pixels_.data(), pixels_.size()),
                                     config_.width, config_.height, scene_.annotations.images);
    }
    if (!result.failed && state_ != ChartEmptyState::None && config_.text.backend != nullptr) {
        draw_chart_text(*config_.text.backend, empty.runs,
                        std::span<std::uint8_t>(pixels_.data(), pixels_.size()), config_.width,
                        config_.height);
    }
    if (!result.failed && state_ == ChartEmptyState::None && config_.text.backend != nullptr) {
        draw_text();
        result.failed = text_failed_;
    }
    if (!result.failed && state_ == ChartEmptyState::None) {
        text_failed_ = false;
        draw_overlay();
        result.failed = text_failed_;
    }
    rendered_ = !result.failed;
    invalid_ = result.failed;
    return result;
}

} // namespace tessera::ui::chart
