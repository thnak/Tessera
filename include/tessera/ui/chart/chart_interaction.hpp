// SPDX-License-Identifier: MIT
//
// ChartInteraction: the interaction controller of an options chart
// (docs/design/chart-interaction.md). It owns the developer's full spec and the interaction state
// (legend toggles, zoom and pan viewport, brush selection, keyboard focus, data point selection,
// the tooltip model) and turns them into the spec to draw: effective_spec() is the full spec
// filtered by the legend and windowed by the viewport. ChartSurface owns one per options surface,
// pushes effective_spec() to the raster before each update() and feeds back the drawn scene
// (set_drawn), so the tooltip and the keyboard bounds always describe what is on screen.
//
// Inputs are raster pixels (the space of OptionsChartScene) or plain values; time is
// advance(dt_ms). Every method is deterministic. Events fire synchronously from the input call that
// caused them, scalar payloads only (chart_events.hpp). The unit allocates when the spec changes,
// never per idle frame.

#pragma once

#include "tessera/ui/chart/chart_brush.hpp"
#include "tessera/ui/chart/chart_events.hpp"
#include "tessera/ui/chart/chart_keynav.hpp"
#include "tessera/ui/chart/chart_legend.hpp"
#include "tessera/ui/chart/chart_overlay_model.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"
#include "tessera/ui/chart/chart_tooltip.hpp"
#include "tessera/ui/chart/chart_viewport.hpp"
#include "tessera/ui/chart/chart_window.hpp"
#include "tessera/ui/input.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tessera::ui {
struct GestureEvent;
}

namespace tessera::ui::chart {

// What a plain drag does on the plot: pan the zoomed window, or sweep a brush selection.
enum class ChartDragMode : std::uint8_t { Pan, Select };

class ChartInteraction final {
public:
    explicit ChartInteraction(ChartSpec base, ChartEvents events = {});

    void set_events(ChartEvents events) {
        events_ = std::move(events);
    }
    // The developer's data changed: legend, domain and brush follow; the zoom window is kept where
    // it still fits.
    void set_base_spec(const ChartSpec& spec);
    [[nodiscard]] const ChartSpec& base_spec() const noexcept {
        return base_;
    }
    // The spec to draw. True from consume_dirty() once after anything that changes it.
    [[nodiscard]] const ChartSpec& effective_spec() const noexcept {
        return effective_;
    }
    bool consume_dirty() noexcept {
        const bool d = dirty_;
        dirty_ = false;
        return d;
    }

    // The scene the raster drew for `drawn` (borrowed; both must outlive their use), and a refresh
    // of what depends on it: the tooltip at the last pointer and the keyboard focus. Call after
    // every raster update.
    void set_drawn(const ChartSpec* drawn, const OptionsChartScene* scene);

    // The text engine and scale the raster draws with: the reset button's box depends on it. Null
    // backend (the default): no button, so no hit either.
    void set_text_context(const ChartTextContext& text) noexcept {
        text_ = text;
    }
    // The crosshair, markers, tooltip, brush and reset-button state for the raster's overlay
    // (chart_overlay.hpp), in raster pixels over the drawn scene. Cheap; the raster dedupes it.
    [[nodiscard]] ChartOverlayModel overlay_model() const;
    // Host preferences. Reduced motion snaps the zoom tween.
    void set_reduced_motion(bool reduced);
    bool advance(double dt_ms);
    [[nodiscard]] bool animating() const noexcept {
        return viewport_.animating();
    }

    // --- pointer (raster pixels) ---
    // Updates the tooltip and fires mouseMove. True when the tooltip changed.
    bool pointer_move(rendering::path::PointF pointer);
    bool pointer_leave();
    [[nodiscard]] const ChartTooltip& tooltip() const noexcept {
        return tooltip_;
    }
    // Fires click with the datum under the pointer (indices -1 on a miss) and toggles that
    // datum's selection (dataPointSelection). True when the selection changed.
    bool click(rendering::path::PointF pointer);

    // --- zoom, pan, selection (need options.chart.zoom.enabled / selection.enabled) ---
    bool wheel(rendering::path::PointF pointer, double notches);
    void set_drag_mode(ChartDragMode mode) noexcept {
        drag_mode_ = mode;
    }
    bool drag_begin(rendering::path::PointF pointer);
    bool drag_move(rendering::path::PointF pointer);
    bool drag_end(rendering::path::PointF pointer);
    // Pinch and drag from the gesture arena (include/tessera/ui/gesture.hpp). Event positions are
    // raster pixels (convert a window position first); a Drag pans, a Pinch zooms around its
    // midpoint, Ended fires zoomed.
    bool gesture(const GestureEvent& event);
    bool reset_zoom();
    [[nodiscard]] const ChartViewport& viewport() const noexcept {
        return viewport_;
    }
    // Zooms the x window to the brush selection (selection zoom).
    bool zoom_to_selection();
    // Programmatic windows for synced charts (chart_sync.hpp), in domain units (category indices).
    // set_brush_window moves the brush selection (false for an invalid window or no change);
    // set_view_window zooms the x window, animated unless `animate` is false (needs zoom enabled).
    bool set_brush_window(const ChartWindow& window);
    bool set_view_window(const ChartWindow& window, bool animate = true);
    // The pointer as a fraction of the plot width, nullopt without a pointer over the plot or when
    // the pointer was set by set_pointer_fraction (so two synced charts do not echo each other).
    // set_pointer_fraction puts the pointer at that fraction (nullopt removes it): the tooltip and
    // the crosshair follow, as for a real pointer. True when the tooltip changed.
    [[nodiscard]] std::optional<double> pointer_fraction() const;
    bool set_pointer_fraction(std::optional<double> fraction);
    [[nodiscard]] const ChartBrush& brush() const noexcept {
        return brush_;
    }
    // The brush window as a pixel range along the category axis of the plot (x for a vertical
    // chart), nullopt without a selection or before the first draw.
    [[nodiscard]] std::optional<std::pair<float, float>> selection_pixels() const;

    // --- legend (indices in the developer's spec) ---
    bool legend_click(std::size_t series);
    bool legend_hover(std::size_t series);
    bool legend_leave();
    [[nodiscard]] const ChartLegendState& legend() const noexcept {
        return legend_;
    }
    [[nodiscard]] std::vector<ChartLegendItem> legend_items() const {
        return tessera::ui::chart::legend_items(base_, legend_);
    }

    // --- keyboard ---
    // Arrows, Home, End, Enter, Space, Escape move the focus over the data points. With Control
    // held and a selection enabled the keys drive the brush instead: Left/Right move it,
    // Shift+Left/Right resize the upper edge, Alt+Left/Right the lower edge, Home selects all.
    bool key(ChartKey key, Modifier modifiers = Modifier::None);
    // The focused point in the developer's spec indices.
    [[nodiscard]] std::optional<ChartFocus> focus() const;
    // Live-region text for the focused point; empty without focus.
    [[nodiscard]] std::string live_text() const;
    // Accessibility children around the focus (labels, bounds in raster pixels, developer indices).
    [[nodiscard]] std::vector<ChartKeyNavChild>
    keynav_children(std::size_t max = kMaxChartKeyNavChildren) const;

    // Data point selection state, in the developer's indices.
    [[nodiscard]] bool is_selected(std::size_t series, std::size_t index) const;
    [[nodiscard]] const std::vector<ChartFocus>& selected_points() const noexcept {
        return selected_;
    }

private:
    void rebuild();
    void apply_window();
    void configure_from_options();
    [[nodiscard]] std::optional<std::pair<double, double>>
    fractions(rendering::path::PointF p) const;
    [[nodiscard]] ChartFocus to_full(const ChartFocus& drawn) const;
    [[nodiscard]] std::optional<ChartFocus> to_drawn(const ChartFocus& full) const;
    [[nodiscard]] bool zoom_enabled() const noexcept {
        return base_.options.zoom.enabled;
    }
    [[nodiscard]] ChartPointEvent point_event(rendering::path::PointF pointer,
                                              const std::optional<ChartTooltipEntry>& datum) const;
    void fire_zoomed();
    bool toggle_selected(const ChartFocus& full);
    bool refresh_tooltip();
    // Legend hover and the reset button's hot state under the pointer; true when either changed.
    bool update_ui_hover(rendering::path::PointF pointer);
    [[nodiscard]] bool over_ui(rendering::path::PointF pointer) const;
    [[nodiscard]] bool over_reset(rendering::path::PointF pointer) const;
    bool brush_key(ChartKey key, Modifier modifiers);

    ChartSpec base_;
    ChartSpec filtered_; // base_ after the legend, before the viewport
    ChartSpec effective_;
    ChartEvents events_;
    ChartLegendState legend_;
    ChartViewport viewport_;
    ChartBrush brush_;
    ChartKeyNav keynav_;
    ChartDomain domain_;
    std::vector<std::size_t> kept_;
    std::size_t offset_ = 0;
    std::vector<ChartFocus> selected_;
    ChartTooltip tooltip_;
    std::optional<rendering::path::PointF> pointer_;
    std::optional<rendering::path::PointF> synced_pointer_; // set by set_pointer_fraction
    const ChartSpec* drawn_spec_ = nullptr;
    const OptionsChartScene* scene_ = nullptr;
    ChartTextContext text_;
    bool reset_hot_ = false;
    ChartDragMode drag_mode_ = ChartDragMode::Pan;
    bool reduced_motion_ = false;
    bool dirty_ = false;
    bool dragging_ = false;
    bool drag_selecting_ = false;
    rendering::path::PointF last_drag_;
    float gesture_dx_ = 0.0f;
    float gesture_dy_ = 0.0f;
};

} // namespace tessera::ui::chart
