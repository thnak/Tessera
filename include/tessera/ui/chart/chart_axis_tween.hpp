// SPDX-License-Identifier: MIT
//
// ChartAxisTween: the axis rescale animation of the composed chart
// (docs/design/chart-axes-composition.md section 4). When an update changes the domain of a value
// axis (the data grew, a series was hidden, a bound was forced) the gridlines and tick labels glide
// from the old domain to the new one while the marks tween by ChartTween. The tween interpolates
// the domain ends in the axis' own space (the logarithm on a log axis, so a rescale is geometric)
// and keeps the target's ticks. Time is an explicit input; nothing reads a clock. Idle means no
// work.
//
// An axis whose scale, base or direction changed, or a different number of axes, snaps: there is no
// meaningful in-between.

#pragma once

#include "tessera/ui/chart/chart_axis.hpp"
#include "tessera/ui/chart/chart_tween.hpp"

#include <span>
#include <vector>

namespace tessera::ui::chart {

class ChartAxisTween {
public:
    // Starts the tween from `from` to `to`, lasting options.dynamic_speed_ms with options.easing.
    // Nothing runs (current() is `to`) when animations are off, reduced motion is set, dynamic is
    // false, the axes are not comparable, or no domain end moved.
    void begin(std::span<const ChartAxis> from, std::span<const ChartAxis> to,
               const ChartAnimationOptions& options);
    // Advances by dt_ms (<= 0 or non-finite does nothing). True when current() changed.
    bool advance(double dt_ms);
    // Jumps to the target.
    void finish();

    [[nodiscard]] bool active() const noexcept {
        return running_;
    }
    // The axes to draw now: the target while idle.
    [[nodiscard]] std::span<const ChartAxis> current() const noexcept {
        return current_;
    }
    [[nodiscard]] double remaining_ms() const noexcept {
        return running_ ? duration_ms_ - elapsed_ms_ : 0.0;
    }

private:
    void refresh();

    std::vector<ChartAxis> from_;
    std::vector<ChartAxis> to_;
    std::vector<ChartAxis> current_;
    animation::Easing easing_;
    double duration_ms_ = 0.0;
    double elapsed_ms_ = 0.0;
    bool running_ = false;
};

} // namespace tessera::ui::chart
