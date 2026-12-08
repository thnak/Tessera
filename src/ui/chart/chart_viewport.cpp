// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_viewport.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

namespace {

bool valid(const ChartWindow& w) noexcept {
    return std::isfinite(w.lo) && std::isfinite(w.hi) && w.hi > w.lo;
}

ChartWindow lerp(const ChartWindow& a, const ChartWindow& b, double t) noexcept {
    return {a.lo + (b.lo - a.lo) * t, a.hi + (b.hi - a.hi) * t};
}

// The window of span `span` that keeps the value at fraction `f` of the old window at fraction `f`
// of the new one.
ChartWindow zoomed_about(const ChartWindow& w, double span, double f) noexcept {
    const double anchor = w.lo + f * w.span();
    return {anchor - f * span, anchor - f * span + span};
}

} // namespace

ChartViewport::ChartViewport(ChartWindow full_x, ChartWindow full_y, ChartZoomType type,
                             double min_span)
    : full_x_(valid(full_x) ? full_x : ChartWindow{0.0, 1.0}),
      full_y_(valid(full_y) ? full_y : ChartWindow{0.0, 1.0}),
      shown_x_(full_x_),
      shown_y_(full_y_),
      target_x_(full_x_),
      target_y_(full_y_),
      from_x_(full_x_),
      from_y_(full_y_),
      pinch_x_(full_x_),
      pinch_y_(full_y_),
      type_(type) {
    set_min_span(min_span);
}

void ChartViewport::set_min_span(double fraction) noexcept {
    min_span_ = std::isfinite(fraction) ? std::clamp(fraction, 1e-6, 1.0) : 0.02;
}

void ChartViewport::set_animation(const ChartAnimationOptions& options) {
    animation_ = options;
}

ChartWindow ChartViewport::clamp(ChartWindow w, const ChartWindow& full) const noexcept {
    const double span = std::clamp(w.span(), full.span() * min_span_, full.span());
    double lo = w.lo + (w.span() - span) * 0.5; // an over-narrow request keeps its centre
    lo = std::clamp(lo, full.lo, full.hi - span);
    return {lo, lo + span};
}

bool ChartViewport::snaps() const noexcept {
    return !animation_.enabled || animation_.reduced_motion || animation_.dynamic_speed_ms <= 0.0 ||
           !animation_.dynamic;
}

void ChartViewport::set_domain(ChartWindow full_x, ChartWindow full_y) {
    if (valid(full_x)) {
        full_x_ = full_x;
    }
    if (valid(full_y)) {
        full_y_ = full_y;
    }
    const auto refit = [](const ChartWindow& w, const ChartWindow& full) {
        return (w.hi <= full.lo || w.lo >= full.hi) ? full : w;
    };
    const ChartWindow x = clamp(refit(target_x_, full_x_), full_x_);
    const ChartWindow y = clamp(refit(target_y_, full_y_), full_y_);
    target_x_ = shown_x_ = from_x_ = x;
    target_y_ = shown_y_ = from_y_ = y;
    running_ = false;
}

bool ChartViewport::zoomed() const noexcept {
    const bool x = type_ != ChartZoomType::Y && target_x_.span() < full_x_.span() * (1.0 - 1e-9);
    const bool y = type_ != ChartZoomType::X && target_y_.span() < full_y_.span() * (1.0 - 1e-9);
    return x || y;
}

bool ChartViewport::commit(ChartWindow x, ChartWindow y, bool animate) {
    if (x == target_x_ && y == target_y_) {
        return false;
    }
    if (animate && !snaps()) {
        from_x_ = shown_x_;
        from_y_ = shown_y_;
        target_x_ = x;
        target_y_ = y;
        elapsed_ms_ = 0.0;
        running_ = true;
        return true;
    }
    target_x_ = shown_x_ = from_x_ = x;
    target_y_ = shown_y_ = from_y_ = y;
    running_ = false;
    return true;
}

bool ChartViewport::zoom_at(double factor, double fx, double fy, bool animate) {
    if (!(std::isfinite(factor) && factor > 0.0)) {
        return false;
    }
    fx = std::clamp(std::isfinite(fx) ? fx : 0.5, 0.0, 1.0);
    fy = std::clamp(std::isfinite(fy) ? fy : 0.5, 0.0, 1.0);
    // Zoom from the target, not the tween, so a wheel burst compounds instead of restarting.
    ChartWindow x = target_x_;
    ChartWindow y = target_y_;
    if (type_ != ChartZoomType::Y) {
        const double span =
            std::clamp(x.span() / factor, full_x_.span() * min_span_, full_x_.span());
        x = clamp(zoomed_about(x, span, fx), full_x_);
    }
    if (type_ != ChartZoomType::X) {
        const double span =
            std::clamp(y.span() / factor, full_y_.span() * min_span_, full_y_.span());
        y = clamp(zoomed_about(y, span, fy), full_y_);
    }
    return commit(x, y, animate);
}

bool ChartViewport::wheel(double notches, double fx, double fy, double step) {
    if (!(std::isfinite(notches) && std::isfinite(step) && step > 1.0)) {
        return false;
    }
    return zoom_at(std::pow(step, notches), fx, fy, true);
}

bool ChartViewport::pan(double dfx, double dfy) {
    if (!(std::isfinite(dfx) && std::isfinite(dfy))) {
        return false;
    }
    ChartWindow x = target_x_;
    ChartWindow y = target_y_;
    if (type_ != ChartZoomType::Y) {
        const double d = -dfx * x.span();
        x = clamp({x.lo + d, x.hi + d}, full_x_);
    }
    if (type_ != ChartZoomType::X) {
        const double d = -dfy * y.span();
        y = clamp({y.lo + d, y.hi + d}, full_y_);
    }
    return commit(x, y, false);
}

void ChartViewport::begin_pinch() noexcept {
    pinch_x_ = target_x_;
    pinch_y_ = target_y_;
}

bool ChartViewport::pinch(double scale, double fx, double fy) {
    if (!(std::isfinite(scale) && scale > 0.0)) {
        return false;
    }
    fx = std::clamp(std::isfinite(fx) ? fx : 0.5, 0.0, 1.0);
    fy = std::clamp(std::isfinite(fy) ? fy : 0.5, 0.0, 1.0);
    ChartWindow x = target_x_;
    ChartWindow y = target_y_;
    if (type_ != ChartZoomType::Y) {
        const double span =
            std::clamp(pinch_x_.span() / scale, full_x_.span() * min_span_, full_x_.span());
        x = clamp(zoomed_about(pinch_x_, span, fx), full_x_);
    }
    if (type_ != ChartZoomType::X) {
        const double span =
            std::clamp(pinch_y_.span() / scale, full_y_.span() * min_span_, full_y_.span());
        y = clamp(zoomed_about(pinch_y_, span, fy), full_y_);
    }
    return commit(x, y, false);
}

bool ChartViewport::reset() {
    return commit(full_x_, full_y_, true);
}

bool ChartViewport::set_window(ChartWindow x, ChartWindow y, bool animate) {
    if (!valid(x) || !valid(y)) {
        return false;
    }
    return commit(type_ == ChartZoomType::Y ? target_x_ : clamp(x, full_x_),
                  type_ == ChartZoomType::X ? target_y_ : clamp(y, full_y_), animate);
}

bool ChartViewport::advance(double dt_ms) {
    if (!running_ || !(std::isfinite(dt_ms) && dt_ms > 0.0)) {
        return false;
    }
    elapsed_ms_ += dt_ms;
    const double duration = animation_.dynamic_speed_ms;
    if (duration <= 0.0 || elapsed_ms_ >= duration) {
        finish();
        return true;
    }
    const auto t = static_cast<double>(
        animation::ease(animation_.easing, static_cast<float>(elapsed_ms_ / duration)));
    shown_x_ = lerp(from_x_, target_x_, t);
    shown_y_ = lerp(from_y_, target_y_, t);
    return true;
}

void ChartViewport::finish() noexcept {
    shown_x_ = from_x_ = target_x_;
    shown_y_ = from_y_ = target_y_;
    running_ = false;
}

} // namespace tessera::ui::chart
