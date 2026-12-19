// SPDX-License-Identifier: MIT
//
// ChartTween: the chart animation unit (docs/design/chart-apexcharts-parity.md section 3,
// docs/design/chart-options-api.md section 5). A deterministic tween over layout records (bar
// rects, scatter marks, point y, sector angles) plus the line-draw dash phase. Time is an explicit
// input (advance(dt_ms), fixed step); the unit never reads a clock, so tests and goldens are exact.
// Pure state: no rendering, no scene, no allocation per advance after the first call that sizes the
// output. An idle tween (is_active() false) does nothing in advance(), so a chart with no running
// tween schedules no wake and presents nothing.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/animation/easing.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace tessera::ui::chart {

// The options-object group 'animations: { enabled, speed, delay, gradually, dynamic }' (times in
// milliseconds, the ApexCharts defaults).
struct ChartAnimationOptions {
    bool enabled = true;
    double speed_ms = 800.0; // initial draw duration of one item
    double delay_ms = 0.0;   // wait before the initial draw starts
    bool gradually = true;   // per-item stagger on the initial draw
    double gradually_delay_ms = 150.0;
    bool dynamic = true;             // tween on data update
    double dynamic_speed_ms = 350.0; // update duration
    double hover_ms = 150.0;         // emphasis in or out
    // ease-in-out, the ApexCharts default.
    animation::Easing easing{animation::EasingKind::CubicBezier, 0.42f, 0.0f, 0.58f, 1.0f};
    bool reduced_motion = false; // the end state at once, whatever else is set
    // Spring easing (animations.easing "spring"): replaces `easing` for the item tweens (initial
    // draw, update, leave) with the step response of a damped spring, see chart_spring_ease. The
    // hover emphasis keeps `easing` (a spring on a 150 ms emphasis only wobbles). Off by default.
    bool spring = false;
    float spring_damping = 0.55f; // damping ratio, 0.1..1: below 1 overshoots a little and settles
};

// The step response of a damped spring over normalised time: 0 at t = 0, exactly 1 at t >= 1, and
// settled (within half a percent) by t = 1 before a linear correction closes the last gap. A
// damping ratio below 1 overshoots the target on the way (a bar springs past its height and back);
// 1 is critically damped (no overshoot). The ratio clamps to 0.1..1. Pure and deterministic.
[[nodiscard]] float chart_spring_ease(float t, float damping_ratio) noexcept;

// The easing the item tweens of `options` apply: the spring when enabled, otherwise `easing`.
[[nodiscard]] float chart_ease(const ChartAnimationOptions& options, float t) noexcept;

// One animated item. 'key' is the source index (a bar, a mark, a point, a sector), so the same
// item matches across data updates. Every field is interpolated; a producer fills the ones its
// chart kind uses and leaves the rest at defaults.
struct ChartTweenRecord {
    enum class Life : std::uint8_t { Stable, Entering, Leaving };

    std::size_t key = 0;
    rendering::rhi::Rect rect;      // bar
    rendering::path::PointF center; // scatter mark
    float radius = 0.0f;            // scatter mark
    float y = 0.0f;                 // line point, in plot pixels
    float start_angle = 0.0f;       // sector, radians
    float end_angle = 0.0f;
    float opacity = 1.0f;
    // 0..1 hover emphasis, written by the tween; the host maps it to size or opacity.
    float emphasis = 0.0f;
    Life life = Life::Stable; // output only; a Leaving record is dropped once its tween ends
};

enum class ChartInitialDraw : std::uint8_t {
    None,     // final state at once
    Grow,     // bars and marks grow from the baseline (per item stagger when gradually)
    LineDraw, // the line is drawn by a dash phase; records are final from the start
    Sweep,    // sectors sweep open from the first sector's start angle
};

enum class ChartGrowAxis : std::uint8_t { Vertical, Horizontal };

// Where an item collapses to: the baseline coordinate in plot pixels (y for Vertical bars, x for
// Horizontal bars).
struct ChartTweenBaseline {
    ChartGrowAxis axis = ChartGrowAxis::Vertical;
    float coord = 0.0f;
};

class ChartTween {
public:
    explicit ChartTween(ChartAnimationOptions options = {})
        : options_(std::move(options)) {}

    void set_options(ChartAnimationOptions options);
    [[nodiscard]] const ChartAnimationOptions& options() const noexcept {
        return options_;
    }

    // Initial draw: replaces all state with 'final' and animates it in per 'mode'.
    void start(std::span<const ChartTweenRecord> final_records, ChartInitialDraw mode,
               ChartTweenBaseline baseline = {});

    // Data update: tween the current records to 'next', matched by key. Keys new to the chart
    // grow and fade in; keys gone shrink and fade out (kept as Leaving until the tween ends). A
    // tween interrupted mid-flight continues from its current values.
    void update(std::span<const ChartTweenRecord> next, ChartTweenBaseline baseline = {});

    // Hover emphasis: tweens that key's 'emphasis' to 1 and every other key's back to 0. A key
    // that is not hovered anymore passes hovered = false (or call with the new key).
    void set_hover(std::size_t key, bool hovered);
    void clear_hover();

    // Advances time by dt_ms (fixed step; <= 0 or non-finite does nothing). Returns true when any
    // output changed, so the host knows to redraw. Does nothing while !is_active().
    bool advance(double dt_ms);

    // Jumps every running tween to its end state.
    void finish();

    // True while any tween (initial, update, hover) still has time left. A chart whose tween is
    // inactive needs no wake and no present.
    [[nodiscard]] bool is_active() const noexcept {
        return running_ || hover_active_;
    }

    // True while some key holds a non-zero emphasis (a hover in, held or fading out). The tween is
    // idle (is_active() false) once the hover settles, but a held emphasis still has to be drawn.
    [[nodiscard]] bool has_emphasis() const noexcept {
        return !hovers_.empty();
    }

    [[nodiscard]] std::span<const ChartTweenRecord> records() const noexcept {
        return current_;
    }

    // LineDraw progress, 0..1 (eased). 1 when no line draw is running.
    [[nodiscard]] float line_progress() const noexcept {
        return line_progress_;
    }
    // The dash phase that shows 'line_progress()' of a path of 'path_length' pixels drawn with the
    // dash array [path_length, path_length]: the GPU path scene animates this phase without
    // re-encoding geometry.
    [[nodiscard]] float line_dash_phase(float path_length) const noexcept;

    // Milliseconds of tween time left (0 when idle); a pacer can sleep to it.
    [[nodiscard]] double remaining_ms() const noexcept;

private:
    struct Item {
        ChartTweenRecord from;
        ChartTweenRecord to;
        double delay_ms = 0.0;
    };
    struct Hover {
        std::size_t key = 0;
        float value = 0.0f;
        float target = 0.0f;
    };

    [[nodiscard]] bool snaps() const noexcept;
    void begin(double duration_ms, double total_ms);
    void refresh();
    void apply_hover();
    void settle_output();

    ChartAnimationOptions options_;
    std::vector<Item> items_;
    std::vector<ChartTweenRecord> current_;
    std::vector<Hover> hovers_;
    ChartInitialDraw mode_ = ChartInitialDraw::None;
    double item_duration_ms_ = 0.0;
    double total_ms_ = 0.0;
    double elapsed_ms_ = 0.0;
    float line_progress_ = 1.0f;
    float sweep_progress_ = 1.0f;
    bool sweeping_ = false;
    bool running_ = false;
    bool hover_active_ = false;
};

} // namespace tessera::ui::chart
