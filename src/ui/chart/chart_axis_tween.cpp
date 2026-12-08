// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_axis_tween.hpp"

#include <cmath>

namespace tessera::ui::chart {
namespace {

bool comparable(const ChartAxis& a, const ChartAxis& b) noexcept {
    return a.scale == b.scale && a.base == b.base && a.reversed == b.reversed;
}

bool same_domain(const ChartAxis& a, const ChartAxis& b) noexcept {
    return a.min == b.min && a.max == b.max;
}

} // namespace

void ChartAxisTween::begin(std::span<const ChartAxis> from, std::span<const ChartAxis> to,
                           const ChartAnimationOptions& options) {
    from_.assign(from.begin(), from.end());
    to_.assign(to.begin(), to.end());
    current_ = to_;
    elapsed_ms_ = 0.0;
    running_ = false;
    easing_ = options.easing;
    duration_ms_ = options.dynamic_speed_ms;
    const bool animate = options.enabled && !options.reduced_motion && options.dynamic &&
                         duration_ms_ > 0.0 && from_.size() == to_.size();
    if (!animate) {
        return;
    }
    bool moved = false;
    for (std::size_t i = 0; i < to_.size(); ++i) {
        if (!comparable(from_[i], to_[i])) {
            return; // a different kind of axis: snap
        }
        moved = moved || !same_domain(from_[i], to_[i]);
    }
    if (!moved) {
        return;
    }
    running_ = true;
    refresh();
}

void ChartAxisTween::refresh() {
    double t = duration_ms_ > 0.0 ? elapsed_ms_ / duration_ms_ : 1.0;
    t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
    if (t > 0.0 && t < 1.0) {
        t = animation::ease(easing_, static_cast<float>(t));
    }
    for (std::size_t i = 0; i < to_.size(); ++i) {
        ChartAxis axis = to_[i];
        if (t < 1.0) {
            const double lo = from_[i].space(from_[i].min) +
                              (to_[i].space(to_[i].min) - from_[i].space(from_[i].min)) * t;
            const double hi = from_[i].space(from_[i].max) +
                              (to_[i].space(to_[i].max) - from_[i].space(from_[i].max)) * t;
            axis.min = axis.from_space(lo);
            axis.max = axis.from_space(hi);
        }
        current_[i] = std::move(axis);
    }
}

bool ChartAxisTween::advance(double dt_ms) {
    if (!running_ || !(dt_ms > 0.0) || !std::isfinite(dt_ms)) {
        return false;
    }
    elapsed_ms_ += dt_ms;
    if (elapsed_ms_ >= duration_ms_) {
        finish();
        return true;
    }
    refresh();
    return true;
}

void ChartAxisTween::finish() {
    running_ = false;
    elapsed_ms_ = duration_ms_;
    current_ = to_;
}

} // namespace tessera::ui::chart
