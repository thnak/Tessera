// SPDX-License-Identifier: MIT
//
// PolarChartRaster: radialBar, gauge, polarArea, radar, funnel and pyramid from a ChartSpec into a
// retained RGBA8 image through the path seam (docs/design/chart-polar.md). It is the polar sibling
// of OptionsChartRaster and keeps its contract: the image is a function of the spec, update()
// redraws only when something changed, text is composited into the same image when the config
// names a text backend, and the last animation frame is bit-identical to a never-animated chart.
//
// Animation (required for every type): the first update() grows the marks in (rings and the gauge
// arc sweep open, wedges fan open, radar vertices travel out from the centre, funnel and pyramid
// segments unfold from their centre line), staggered per item when animations.gradually; set_spec()
// and a legend toggle tween the old marks to the new ones by identity; hover and keyboard focus
// run an emphasis tween; reduced motion shows the end state at once. A static chart schedules
// nothing.
//
// Interaction: hit model (mark_at), hover emphasis, a tooltip through the shared overlay, a roving
// keyboard focus (ChartKey, with a live-region label and accessibility children), legend toggle by
// item, per-point text (describe, data_table).
//
// Not wired: zoom, pan, brush (they do not apply to a polar chart) and the legend-click event
// plumbing of ChartInteraction, which reads cartesian scenes; use legend_hit() and toggle_hidden().

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_keynav.hpp"
#include "tessera/ui/chart/chart_polar.hpp"
#include "tessera/ui/chart/chart_polar_draw.hpp"
#include "tessera/ui/chart/chart_raster.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"
#include "tessera/ui/chart/chart_tween.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace tessera::ui::chart {

struct PolarChartConfig {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    ChartSpec spec;
    path::Rgba8 background{0, 0, 0, 0};
    // The text engine and device scale; backend null draws no text (the values stay in describe()).
    ChartTextContext text;
};

class PolarChartRaster final {
public:
    // Throws std::invalid_argument for a zero or oversized raster (kMaxChartRaster*), a type that
    // is not polar, or a spec with an Error diagnostic; what() names the first diagnostic.
    PolarChartRaster(path::PathRasterizer& rasterizer, const PolarChartConfig& config);

    // Replaces the spec (same size). False, with the old spec kept, for an Error diagnostic or a
    // non-polar type; `diagnostics` receives the full list. Hidden legend items are kept by index.
    [[nodiscard]] bool set_spec(const ChartSpec& spec,
                                std::vector<ChartDiagnostic>* diagnostics = nullptr);

    [[nodiscard]] ChartRasterUpdate update();
    void invalidate() noexcept {
        invalid_ = true;
    }

    // Animation. advance() moves the tween (true when the drawn marks changed), animating() is
    // true while a tween has time left; the host calls advance(dt) per frame, then update().
    bool advance(double dt_ms);
    [[nodiscard]] bool animating() const noexcept {
        return tween_.is_active();
    }
    void set_reduced_motion(bool reduced);
    [[nodiscard]] const ChartTween& tween() const noexcept {
        return tween_;
    }

    // Hover: the mark under `point` (raster pixels) gains emphasis; a miss clears. True when the
    // hovered mark changed. Needs one update() first.
    bool set_hover_point(path::PointF point);
    bool clear_hover();
    [[nodiscard]] std::optional<std::size_t> hovered() const noexcept {
        return hover_;
    }
    [[nodiscard]] std::optional<std::size_t> mark_at(path::PointF point) const noexcept;

    // Keyboard: arrows walk the marks (a radar: left and right along the spokes of a series, up
    // and down between series), Home and End jump, Enter and Space activate, Escape clears.
    ChartKeyNavResult key(ChartKey key);
    [[nodiscard]] std::optional<std::size_t> focus() const noexcept {
        return focus_;
    }
    [[nodiscard]] std::string live_text() const;
    [[nodiscard]] std::vector<ChartKeyNavChild>
    children(std::size_t max = kMaxChartKeyNavChildren) const;

    // Legend items (points, or series for a radar): the item under `point`, and the toggle that
    // hides or shows it (the marks tween). A gauge has no legend; toggling is refused (false).
    [[nodiscard]] std::optional<std::size_t> legend_hit(path::PointF point) const noexcept;
    bool toggle_hidden(std::size_t item);
    [[nodiscard]] bool hidden(std::size_t item) const noexcept {
        return item < hidden_.size() && hidden_[item];
    }

    // Text for assistive technology: the one-line alternative and the data table fallback.
    [[nodiscard]] std::string describe() const {
        return describe_polar_chart(config_.spec);
    }
    [[nodiscard]] PolarDataTable data_table() const {
        return polar_data_table(config_.spec);
    }
    // The tooltip of the hovered (else focused) mark; not visible without one.
    [[nodiscard]] ChartTooltip tooltip() const;

    [[nodiscard]] const ChartSpec& spec() const noexcept {
        return config_.spec;
    }
    [[nodiscard]] const PolarLayout& layout() const noexcept {
        return layout_;
    }
    [[nodiscard]] const ChartTextLayout& text() const noexcept {
        return text_;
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
    void rebuild();
    void sync_tween();
    void draw_text();
    void draw_overlay();
    void set_emphasis(std::optional<std::size_t> mark);
    [[nodiscard]] float scale() const noexcept {
        return config_.text.scale > 0.0f ? config_.text.scale : 1.0f;
    }
    [[nodiscard]] std::span<const bool> hidden_span() const noexcept {
        return {hidden_.data(), std::min(hidden_count_, hidden_.size())};
    }

    path::PathRasterizer* rasterizer_;
    PolarChartConfig config_;
    OptionsChartPalette palette_;
    PolarLayout layout_;
    ChartTextLayout text_;
    std::vector<path::PathShape> legend_shapes_;
    std::vector<ChartTextRun> labels_;
    std::vector<PolarMark> animated_;
    PolarShapes shapes_;
    std::vector<std::uint8_t> pixels_;
    std::array<bool, kMaxPolarItems> hidden_{};
    std::size_t hidden_count_ = 0;
    ChartTween tween_;
    OptionsChartScene overlay_scene_; // only its plot is read by the overlay of a non-bar chart
    std::optional<std::size_t> hover_;
    std::optional<std::size_t> focus_;
    bool text_failed_ = false;
    bool rendered_ = false;
    bool invalid_ = true;
    bool layout_dirty_ = true;
    bool tween_ready_ = false;
    bool host_reduced_motion_ = false;
};

} // namespace tessera::ui::chart
