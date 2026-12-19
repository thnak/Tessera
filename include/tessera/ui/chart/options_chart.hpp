// SPDX-License-Identifier: MIT
//
// Options-object chart raster (docs/design/chart-options-api.md): bars (grouped, stacked, 100%
// stacked, horizontal, negatives), scatter / bubble, and line / area drawn from a ChartSpec into a
// retained RGBA8 image through the path seam. Like the pie raster there is no column ring: the
// image is a function of the spec, so update() redraws it when the spec changed and does nothing
// otherwise.
//
// The pure half is build_options_chart_scene: spec and size in, plot geometry and path shapes out,
// with no rasterizer. It composes chart_scale.hpp (nice axes), chart_bar_layout.hpp and
// chart_scatter_layout.hpp, so the drawn marks and the probe/tooltip units agree by construction.
//
// Text (docs/design/chart-text.md): the path seam has no text, so tick labels, axis titles, the
// chart title and subtitle, the legend and data labels are glyph runs composited into the same
// retained image after the shapes. They are drawn only when the config names a text backend
// (OptionsChartConfig::text); without one the chart is exactly what it was, and the values stay in
// describe_options_chart() for the accessibility tree either way.
//
// Animation (docs/design/chart-apexcharts-parity.md section 3): when spec.options.animations is
// enabled the raster owns a ChartTween over the bar rects and scatter marks. The first update()
// starts the initial draw (Grow: bars from the baseline, marks from radius 0); set_spec() tweens
// the old records to the new ones by source index. The host calls advance(dt_ms) per frame while
// animating() and update() redraws; while the tween runs the image comes from the tweened records
// (options_chart_animation.hpp), and once it ends from the final scene, so the last frame is
// bit-identical to a never-animated chart. A chart with animations off, or a tween that is idle,
// does nothing in advance() and update(). Line and area animate through point records: a
// left-to-right reveal on the first draw and a point tween on a data update (pie and donut keep
// their own factories). Hover, selection and series highlight states, annotations, the no-data and
// loading states, responsive rules and the update API are in chart-states.md, chart-annotations.md,
// chart-responsive.md and chart-update-api.md.
//
// Fill, stroke and pattern (docs/design/chart-apexcharts-parity.md section 2): options.fill (solid,
// stepped gradient bands, hatch patterns), plotOptions.bar.border_radius, options.stroke (curve,
// width, dash), options.markers and options.grid.stroke_dash_array are drawn by this raster from
// the pure units chart_pattern.hpp, chart_gradient.hpp, chart_shape.hpp and chart_curve.hpp.

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/chart/chart_axis.hpp"
#include "tessera/ui/chart/chart_axis_tween.hpp"
#include "tessera/ui/chart/chart_bar_layout.hpp"
#include "tessera/ui/chart/chart_composed.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_overlay_model.hpp"
#include "tessera/ui/chart/chart_raster.hpp"
#include "tessera/ui/chart/chart_scatter_layout.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"
#include "tessera/ui/chart/chart_tween.hpp"
#include "tessera/ui/chart/chart_update.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace tessera::ui::chart {

// Empty space kept around the plot, in pixels.
inline constexpr float kOptionsChartInset = 8.0f;

struct OptionsChartPalette {
    std::vector<path::Rgba8> series;
    path::Rgba8 grid;
    path::Rgba8 axis;
};

// The palette a spec draws with: options.colors when set, otherwise the theme mode's defaults.
[[nodiscard]] OptionsChartPalette options_chart_palette(const ChartOptions& options);

struct OptionsChartScene {
    std::vector<path::PathShape> shapes;  // draw order: grid, axis lines, marks
    rendering::rhi::Rect plot;            // raster pixels
    std::vector<ChartBarRect> bars;       // bar charts; rect in raster pixels
    std::vector<ChartScatterMark> marks;  // scatter and bubble; centre in raster pixels
    std::vector<std::size_t> mark_series; // the series of marks[i]
    double value_min = 0.0;               // the value axis (bar) or y axis (scatter, bubble)
    double value_max = 1.0;
    double x_min = 0.0; // the x axis of a scatter or bubble chart
    double x_max = 1.0;
    std::vector<double> value_ticks; // gridline values inside the domain
    std::vector<double> x_ticks;
    std::size_t static_shapes = 0; // shapes[0, static_shapes) are grid and axes; marks follow
    // Where bars grow from, raster pixels: the y of value 0 (vertical bars) or its x (horizontal).
    float baseline = 0.0f;
    bool horizontal = false; // bars grow along x
    // Line and area charts: per series, one point per category in raster pixels; a gap (a missing
    // or non-finite value) has a NaN y.
    std::vector<std::vector<path::PointF>> line_points;
    // The number of categories of a bar, line or area chart.
    std::size_t categories = 0;
    // Text: the layout of the titles, axis labels and legend (an empty layout when the chart has no
    // text backend or the raster is too small for any), the data label runs, and the legend swatch
    // shapes drawn over the marks. Data labels are not drawn while a tween runs.
    ChartTextLayout text;
    std::vector<ChartTextRun> data_labels;
    std::vector<path::PathShape> overlay;
    // options.annotations (chart_annotation_layout.hpp): the bands are inside `shapes` (under the
    // marks, counted in static_shapes); this holds what is drawn over the marks, the words and
    // the images.
    ChartAnnotationDraw annotations;
    // Composed (mixed) charts (chart_composed.hpp, docs/design/chart-axes-composition.md); the
    // fields above are filled too: bars hold the column series, line_points every series (empty for
    // a column series), marks the line and area points as hover targets, value_min, value_max and
    // value_ticks axis 0 and baseline its zero line.
    bool composed = false;
    std::vector<ChartAxis> axes;              // one per value axis
    std::vector<ChartSeriesKind> series_kind; // per spec series
    std::vector<std::size_t> series_axis;
    std::vector<std::ptrdiff_t> series_below; // stacked area: the series under this one, or -1
    std::vector<float> category_frac;         // 0..1 along the category axis, per category
    std::vector<ChartTickLabelRef> tick_labels;
};

// What an options chart shows instead of its data (options.no_data, options.loading;
// chart_empty_state.hpp). Loading wins over NoData; NoData needs no_data.enabled and no finite
// value in any series.
enum class ChartEmptyState : std::uint8_t { None, NoData, Loading };
[[nodiscard]] bool chart_has_data(const ChartSpec& spec) noexcept;
[[nodiscard]] ChartEmptyState chart_empty_state(const ChartSpec& spec) noexcept;

// The held states a frame draws besides the tween records (options_chart_animation.hpp): the
// selected keys, and the series identity being highlighted with its eased strength (0..1).
struct OptionsChartStateView {
    std::span<const std::size_t> selected;
    std::optional<std::size_t> highlight_id;
    float highlight = 0.0f;
};
// The opacity the series other than the highlighted one fall to.
inline constexpr float kOptionsChartHighlightDim = 0.35f;

// Geometry for a bar, scatter, bubble, line or area spec; an empty scene (no shapes) for any other
// type, a spec with errors, or a raster too small to hold the inset plot. With a text context the
// plot is what the text leaves (build, lay out the labels, build again at the smaller plot); a
// raster too small for the text keeps the inset plot and no text.
[[nodiscard]] OptionsChartScene build_options_chart_scene(const ChartSpec& spec,
                                                          std::uint32_t width, std::uint32_t height,
                                                          const ChartTextContext* text = nullptr);

// Role-neutral text alternative: the chart kind, then every series with its per-point values
// ("Sales: Q1 10, Q2 -5"). At most 200 points are listed, then "and N more".
[[nodiscard]] std::string describe_options_chart(const ChartSpec& spec);

struct OptionsChartConfig {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    ChartSpec spec;
    path::Rgba8 background{0, 0, 0, 0};
    // The text engine and device scale; backend null draws no text. The backend must outlive the
    // raster. Set scale to the device pixel ratio of a raster sized in device pixels.
    ChartTextContext text;
};

class OptionsChartRaster final {
public:
    // Throws std::invalid_argument for a zero or oversized raster (kMaxChartRaster*), a type this
    // raster does not draw (line, area, pie, donut have their own factories) or a spec with an
    // Error diagnostic; what() names the first diagnostic code and path.
    OptionsChartRaster(path::PathRasterizer& rasterizer, const OptionsChartConfig& config);
    ~OptionsChartRaster();
    OptionsChartRaster(const OptionsChartRaster&) = delete;
    OptionsChartRaster& operator=(const OptionsChartRaster&) = delete;

    // Replaces the spec (same size). False, with the old spec kept, when the new one has an Error
    // diagnostic or an unsupported type; `diagnostics` receives the full list either way.
    [[nodiscard]] bool set_spec(const ChartSpec& spec,
                                std::vector<ChartDiagnostic>* diagnostics = nullptr);

    [[nodiscard]] ChartRasterUpdate update();
    void invalidate() noexcept {
        invalid_ = true;
    }

    // Advances the chart animation by dt_ms (fixed step). True when the drawn marks changed, so
    // the next update() redraws. False, and no work, for a static chart, an idle tween or an
    // update() that has not run yet.
    bool advance(double dt_ms);
    // True while a tween has time left: the host needs a frame per tick until it turns false.
    [[nodiscard]] bool animating() const noexcept {
        return tween_.is_active() || axis_tween_.active() ||
               highlight_value_ != highlight_target_ || loading_animates();
    }
    // The host's prefers-reduced-motion: the end state at once, whatever the spec asks.
    void set_reduced_motion(bool reduced);
    [[nodiscard]] const ChartTween& tween() const noexcept {
        return tween_;
    }
    // Hover emphasis (probe_bar / probe_scatter -> ChartTween::set_hover): the bar or mark under
    // `point` (raster pixels, the space of scene().bars and scene().marks) grows and the rest stay
    // as they are; a miss clears the hover. True when the hovered item changed, so the next
    // update() redraws. Needs one update() first. Works with animations off too, then instantly.
    bool set_hover_point(path::PointF point);
    bool clear_hover();
    [[nodiscard]] std::optional<std::size_t> hovered_key() const noexcept {
        return hover_key_;
    }
    // The tween key (options_chart_key) of the bar, mark or line point under `point` (raster
    // pixels); a line or area point counts within 10 px (scaled by the text context's scale).
    // nullopt for a miss, before the first update(), and in an empty state.
    [[nodiscard]] std::optional<std::size_t> key_at(path::PointF point) const;

    // Selection (options.states.active): a click on an item selects it, a click on a selected
    // item clears it; options.states.allow_multiple_selection keeps the others. The selected items
    // take the active filter and the others its dim_others, at once (a held state, not a tween).
    // True when the selection changed, so the next update() redraws. Keys survive set_spec like
    // the hover key; a key that no longer exists draws nothing.
    bool toggle_select_point(path::PointF point);
    bool set_selected_keys(std::vector<std::size_t> keys);
    bool clear_selection();
    [[nodiscard]] std::span<const std::size_t> selected_keys() const noexcept {
        return selection_.keys();
    }

    // Series highlight (legend hover): the series in slot `series` stays and every other series
    // eases to 35% opacity over animations.hover_ms (instantly with reduced motion or animations
    // off); nullopt eases back. True when the target changed.
    bool set_series_highlight(std::optional<std::size_t> series);
    [[nodiscard]] std::optional<std::size_t> series_highlight() const noexcept;

    // Dynamic updates (docs/design/chart-update-api.md), the ApexCharts updateSeries,
    // updateOptions and appendData on the options record. Each replaces the held spec (validated
    // like set_spec: false with the old spec kept, diagnostics filled) and the next update()
    // tweens the drawn items to it by stable key; animate = false snaps instead.
    bool update_series(std::vector<ChartSeriesSpec> series, bool animate = true,
                       std::vector<ChartDiagnostic>* diagnostics = nullptr);
    bool update_options(const ChartOptions& options, bool animate = true,
                        std::vector<ChartDiagnostic>* diagnostics = nullptr);
    bool append_data(const ChartAppend& append, bool animate = true,
                     std::vector<ChartDiagnostic>* diagnostics = nullptr);
    // The append route the last append_data took: the incremental refill (true) or the full
    // rebuild (false). The first draw and every non-append change rebuild; an append that
    // extends the data inside the held scale and keeps the plot refills the held scene instead.
    [[nodiscard]] bool last_append_incremental() const noexcept {
        return last_append_incremental_;
    }
    [[nodiscard]] ChartEmptyState empty_state() const noexcept {
        return state_;
    }

    // The interaction overlay (chart_overlay.hpp): crosshair, hover markers, tooltip, brush and
    // the reset button, drawn over the image after the marks and the text. True when it differs
    // from the one held, so the next update() redraws; an equal model does no work.
    bool set_overlay(const ChartOverlayModel& model);
    [[nodiscard]] const ChartOverlayModel& overlay() const noexcept {
        return overlay_;
    }
    [[nodiscard]] const ChartSpec& spec() const noexcept {
        return config_.spec;
    }
    [[nodiscard]] const OptionsChartScene& scene() const noexcept {
        return scene_;
    }
    [[nodiscard]] std::span<const std::uint8_t> pixels() const noexcept {
        return pixels_;
    }
    [[nodiscard]] std::uint32_t width() const noexcept {
        return config_.width;
    }
    [[nodiscard]] std::uint32_t height() const noexcept {
        return config_.height;
    }

private:
    void draw_text();
    void draw_overlay();
    void rebuild_scene();
    [[nodiscard]] bool single_pass() const noexcept;
    [[nodiscard]] bool loading_animates() const noexcept;
    bool advance_highlight(double dt_ms);
    [[nodiscard]] OptionsChartStateView state_view() const;
    [[nodiscard]] bool replace_spec(ChartSpec spec, bool animate,
                                    std::vector<ChartDiagnostic>* diagnostics);
    void premultiply_for_next_pass();
    // Records the pending append (dirty range + the append) for the next rebuild, and clears
    // the extents the refill reads. Defined with the incremental state in options_chart.cpp.
    void note_pending_append(const ChartAppend& append, const ChartAppendEffect& effect);

    path::PathRasterizer* rasterizer_;
    OptionsChartConfig config_; // config_.spec is the resolved spec (responsive rules applied)
    ChartSpec authored_;        // the spec as the developer wrote it, with its responsive rules
    OptionsChartScene scene_;
    std::vector<std::uint8_t> pixels_;
    ChartTween tween_;
    ChartAxisTween axis_tween_; // gridlines and tick labels of a composed chart rescale
    std::vector<ChartTextRun> moved_runs_;
    ChartOverlayModel overlay_;
    bool text_failed_ = false;
    bool rendered_ = false;
    bool invalid_ = true;
    bool spec_changed_ = true; // scene_ and the tween must be rebuilt from the spec
    bool scene_ready_ = false; // the tween holds a first state
    bool host_reduced_motion_ = false;
    ChartType scene_type_ = ChartType::Bar;
    std::optional<std::size_t> hover_key_; // a tween key, see options_chart_key
    ChartSelection selection_;
    std::optional<std::size_t> highlight_id_; // a series identity (options_chart_series_id)
    float highlight_value_ = 0.0f;
    float highlight_target_ = 0.0f;
    ChartEmptyState state_ = ChartEmptyState::None;
    double loading_phase_ms_ = 0.0;
    bool was_empty_ = false;
    bool snap_next_ = false; // the next spec change snaps instead of tweening (animate = false)
    // The incremental append state: held by pointer because its type is internal
    // (options_chart_incremental.hpp, not installed) and this header stays free of it.
    struct IncrementalState;
    std::unique_ptr<IncrementalState> incremental_;
    bool last_append_incremental_ = false;
};

} // namespace tessera::ui::chart
