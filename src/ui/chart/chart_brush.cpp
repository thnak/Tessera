// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_brush.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

ChartBrush::ChartBrush(ChartWindow domain, double min_span, double step)
    : domain_(domain.hi > domain.lo && std::isfinite(domain.lo) && std::isfinite(domain.hi)
                  ? domain
                  : ChartWindow{0.0, 1.0}),
      window_(domain_),
      min_span_(std::isfinite(min_span) ? std::clamp(min_span, 1e-6, 1.0) : 0.02),
      step_(std::isfinite(step) ? std::clamp(step, 1e-6, 1.0) : 0.05) {}

void ChartBrush::set_domain(ChartWindow domain) {
    if (!(std::isfinite(domain.lo) && std::isfinite(domain.hi) && domain.hi > domain.lo)) {
        return;
    }
    domain_ = domain;
    handle_ = ChartBrushHandle::None;
    const double lo = std::clamp(window_.lo, domain_.lo, domain_.hi);
    const double hi = std::clamp(window_.hi, domain_.lo, domain_.hi);
    window_ = hi - lo >= domain_.span() * min_span_ ? ChartWindow{lo, hi} : domain_;
}

bool ChartBrush::apply(double lo, double hi) noexcept {
    const double min_width = domain_.span() * min_span_;
    lo = std::clamp(lo, domain_.lo, domain_.hi);
    hi = std::clamp(hi, domain_.lo, domain_.hi);
    if (hi - lo < min_width) {
        return false;
    }
    const ChartWindow next{lo, hi};
    if (next == window_) {
        return false;
    }
    window_ = next;
    return true;
}

bool ChartBrush::set_window(ChartWindow window) {
    if (!(std::isfinite(window.lo) && std::isfinite(window.hi) && window.hi > window.lo)) {
        return false;
    }
    return apply(window.lo, window.hi);
}

ChartBrushHandle ChartBrush::hit(double position, double slop) const noexcept {
    if (!std::isfinite(position)) {
        return ChartBrushHandle::None;
    }
    if (!selected()) {
        return ChartBrushHandle::Outside;
    }
    slop = std::isfinite(slop) ? std::max(slop, 0.0) : 0.0;
    const double d_start = std::fabs(position - window_.lo);
    const double d_end = std::fabs(position - window_.hi);
    if (d_start <= slop || d_end <= slop) {
        return d_start <= d_end ? ChartBrushHandle::Start : ChartBrushHandle::End;
    }
    return position > window_.lo && position < window_.hi ? ChartBrushHandle::Body
                                                          : ChartBrushHandle::Outside;
}

bool ChartBrush::begin_drag(ChartBrushHandle handle, double position) noexcept {
    if (handle == ChartBrushHandle::None || !std::isfinite(position)) {
        return false;
    }
    handle_ = handle;
    grab_ = position - window_.lo;
    anchor_ = std::clamp(position, domain_.lo, domain_.hi);
    return true;
}

bool ChartBrush::drag_to(double position) noexcept {
    if (!dragging() || !std::isfinite(position)) {
        return false;
    }
    const double min_width = domain_.span() * min_span_;
    switch (handle_) {
    case ChartBrushHandle::Start:
        return apply(std::min(position, window_.hi - min_width), window_.hi);
    case ChartBrushHandle::End:
        return apply(window_.lo, std::max(position, window_.lo + min_width));
    case ChartBrushHandle::Body: {
        const double span = window_.span();
        const double lo = std::clamp(position - grab_, domain_.lo, domain_.hi - span);
        return apply(lo, lo + span);
    }
    case ChartBrushHandle::Outside: {
        const double lo = std::min(anchor_, position);
        const double hi = std::max(anchor_, position);
        // Below the min span the window keeps its last valid state, so a click does not select.
        return apply(lo, hi);
    }
    case ChartBrushHandle::None:
        break;
    }
    return false;
}

bool ChartBrush::end_drag() noexcept {
    const bool was = dragging();
    handle_ = ChartBrushHandle::None;
    return was;
}

bool ChartBrush::step(ChartBrushStep action) noexcept {
    const double d = domain_.span() * step_;
    const double span = window_.span();
    switch (action) {
    case ChartBrushStep::MoveLeft: {
        const double lo = std::max(window_.lo - d, domain_.lo);
        return apply(lo, lo + span);
    }
    case ChartBrushStep::MoveRight: {
        const double lo = std::min(window_.lo + d, domain_.hi - span);
        return apply(lo, lo + span);
    }
    case ChartBrushStep::GrowStart:
        return apply(window_.lo - d, window_.hi);
    case ChartBrushStep::ShrinkStart:
        return apply(window_.lo + d, window_.hi);
    case ChartBrushStep::GrowEnd:
        return apply(window_.lo, window_.hi + d);
    case ChartBrushStep::ShrinkEnd:
        return apply(window_.lo, window_.hi - d);
    case ChartBrushStep::SelectAll:
        return apply(domain_.lo, domain_.hi);
    }
    return false;
}

} // namespace tessera::ui::chart
