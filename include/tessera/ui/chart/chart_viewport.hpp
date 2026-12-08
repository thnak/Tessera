// SPDX-License-Identifier: MIT
//
// ChartViewport: zoom and pan state of an options chart (docs/design/chart-interaction.md section
// 1). A window on the x domain and one on the y domain, inside the full domain of the data. Pure
// state with explicit inputs: the pointer is a fraction of the plot (0..1 along each axis, y from
// the bottom), time is advance(dt_ms), so tests and goldens are exact and nothing reads a clock.
//
// Zoom and wheel steps and a reset animate over `ChartAnimationOptions::dynamic_speed_ms` with its
// easing (the ChartTween conventions); a drag pan and a pinch follow the fingers at once. Reduced
// motion, or animations off, snaps every change. An idle viewport (animating() false) does nothing
// in advance(), so it schedules no wake.

#pragma once

#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_tween.hpp"

#include <cstdint>

namespace tessera::ui::chart {

struct ChartWindow {
    double lo = 0.0;
    double hi = 1.0;

    [[nodiscard]] double span() const noexcept {
        return hi - lo;
    }
    bool operator==(const ChartWindow&) const = default;
};

class ChartViewport {
public:
    ChartViewport() = default;
    // `min_span` is the narrowest window as a fraction of the full span, clamped to (0, 1].
    ChartViewport(ChartWindow full_x, ChartWindow full_y, ChartZoomType type = ChartZoomType::X,
                  double min_span = 0.02);

    // New full domain (the data changed): the windows are kept where they still fit, clamped into
    // the new domain, and reset when they no longer overlap it.
    void set_domain(ChartWindow full_x, ChartWindow full_y);
    void set_type(ChartZoomType type) noexcept {
        type_ = type;
    }
    void set_min_span(double fraction) noexcept;
    void set_animation(const ChartAnimationOptions& options);

    [[nodiscard]] ChartZoomType type() const noexcept {
        return type_;
    }
    [[nodiscard]] const ChartWindow& full_x() const noexcept {
        return full_x_;
    }
    [[nodiscard]] const ChartWindow& full_y() const noexcept {
        return full_y_;
    }
    // What the chart draws now (mid-tween while animating) and where the tween ends.
    [[nodiscard]] const ChartWindow& window_x() const noexcept {
        return shown_x_;
    }
    [[nodiscard]] const ChartWindow& window_y() const noexcept {
        return shown_y_;
    }
    [[nodiscard]] const ChartWindow& target_x() const noexcept {
        return target_x_;
    }
    [[nodiscard]] const ChartWindow& target_y() const noexcept {
        return target_y_;
    }
    // True when a target window is narrower than the full domain on a zoomable axis.
    [[nodiscard]] bool zoomed() const noexcept;

    // Zoom by `factor` (above 1 magnifies) keeping the data under the pointer fixed. fx, fy are the
    // pointer as a fraction of the plot. Only the zoom type's axes change. True when a target
    // moved; a request past the clamps keeps the clamped window and returns false when nothing
    // changed.
    bool zoom_at(double factor, double fx, double fy, bool animate = true);
    // A wheel step: `notches` positive zooms in, one notch is a factor of `step`.
    bool wheel(double notches, double fx, double fy, double step = 1.25);
    // Drag pan: the content follows the pointer, so a drag of (dfx, dfy) plot fractions moves the
    // window the other way. Snaps.
    bool pan(double dfx, double dfy);
    // Pinch: begin_pinch() records the windows, pinch() sets them to the recorded ones zoomed by
    // `scale` (the gesture's current distance over its first) around the midpoint. Snaps.
    void begin_pinch() noexcept;
    bool pinch(double scale, double fx, double fy);
    // Back to the full domain (animated).
    bool reset();
    // Sets both target windows, clamped. `animate` false snaps.
    bool set_window(ChartWindow x, ChartWindow y, bool animate = true);

    // Moves the tween by dt_ms (<= 0 or non-finite does nothing). True when the shown window moved.
    bool advance(double dt_ms);
    [[nodiscard]] bool animating() const noexcept {
        return running_;
    }
    // Jumps the shown windows to the targets.
    void finish() noexcept;

private:
    [[nodiscard]] ChartWindow clamp(ChartWindow w, const ChartWindow& full) const noexcept;
    [[nodiscard]] bool snaps() const noexcept;
    bool commit(ChartWindow x, ChartWindow y, bool animate);

    ChartWindow full_x_;
    ChartWindow full_y_;
    ChartWindow shown_x_;
    ChartWindow shown_y_;
    ChartWindow target_x_;
    ChartWindow target_y_;
    ChartWindow from_x_;
    ChartWindow from_y_;
    ChartWindow pinch_x_;
    ChartWindow pinch_y_;
    ChartZoomType type_ = ChartZoomType::X;
    double min_span_ = 0.02;
    ChartAnimationOptions animation_ = chart_animations_off();
    double elapsed_ms_ = 0.0;
    bool running_ = false;
};

} // namespace tessera::ui::chart
