// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_axis.hpp"
#include "tessera/ui/chart/chart_scale.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {
namespace {

constexpr double kGrid = 1048576.0; // 2^20: dyadic, so the snapped value divides exactly

double snap(double t) noexcept {
    return std::nearbyint(t * kGrid) / kGrid;
}

// base^e by repeated multiplication: exact for the powers of 10 a double can hold, and the same on
// every host (std::pow is allowed to differ in the last bit).
double int_pow(double base, int e) noexcept {
    double r = 1.0;
    for (int i = 0; i < std::abs(e); ++i) {
        r *= base;
    }
    return e >= 0 ? r : 1.0 / r;
}

double log_in(double v, double base) noexcept {
    return std::log(v) / std::log(base);
}

double valid_base(double base) noexcept {
    return (std::isfinite(base) && base > 1.0) ? base : 10.0;
}

ChartAxis make_linear(double lo, double hi, const ChartAxisInput& in, int ticks) {
    ChartAxis a;
    a.reversed = in.reversed;
    if (!(std::isfinite(lo) && std::isfinite(hi)) || lo > hi) {
        lo = 0.0;
        hi = 1.0;
    }
    const ChartNiceScale nice = chart_nice_scale(lo, hi, ticks, in.include_zero);
    double dmin = in.min.value_or(nice.min);
    double dmax = in.max.value_or(nice.max);
    if (!(std::isfinite(dmin) && std::isfinite(dmax) && dmax > dmin)) {
        dmin = nice.min;
        dmax = nice.max;
    }
    a.min = dmin;
    a.max = dmax;
    // Ticks follow the final domain, so a forced range still gets round ticks.
    const ChartNiceScale for_ticks =
        (dmin == nice.min && dmax == nice.max) ? nice : chart_nice_scale(dmin, dmax, ticks, false);
    const double eps = (dmax - dmin) * 1e-9;
    for (const double t : chart_nice_ticks(for_ticks)) {
        if (t >= dmin - eps && t <= dmax + eps) {
            a.ticks.push_back(t);
        }
    }
    return a;
}

ChartAxis make_log(double lo, double hi, const ChartAxisInput& in, int ticks) {
    ChartAxis a;
    a.scale = ChartAxisScale::Log;
    a.base = valid_base(in.log_base);
    a.reversed = in.reversed;
    if (!(std::isfinite(lo) && std::isfinite(hi) && lo > 0.0 && hi >= lo)) {
        lo = 1.0;
        hi = a.base;
    }
    const auto lo_power = [&] {
        return int_pow(a.base, static_cast<int>(std::floor(log_in(lo, a.base) + 1e-12)));
    };
    const auto hi_power = [&] {
        return int_pow(a.base, static_cast<int>(std::ceil(log_in(hi, a.base) - 1e-12)));
    };
    a.min = (in.min && *in.min > 0.0) ? *in.min : lo_power();
    a.max = (in.max && *in.max > 0.0) ? *in.max : hi_power();
    if (!(a.max > a.min)) {
        a.max = a.min * a.base;
    }
    a.ticks = chart_log_ticks(a.min, a.max, a.base, ticks);
    return a;
}

} // namespace

double ChartAxis::space(double v) const noexcept {
    return scale == ChartAxisScale::Log ? log_in(v, valid_base(base)) : v;
}

double ChartAxis::from_space(double s) const noexcept {
    if (scale != ChartAxisScale::Log) {
        return s;
    }
    const double b = valid_base(base);
    const double whole = std::nearbyint(s);
    if (std::fabs(s - whole) < 1e-12 && std::fabs(whole) < 300.0) {
        return int_pow(b, static_cast<int>(whole)); // a power of the base is exact
    }
    return std::exp(s * std::log(b));
}

bool ChartAxis::plottable(double v) const noexcept {
    return std::isfinite(v) && (scale == ChartAxisScale::Linear || v > 0.0);
}

bool ChartAxis::contains(double v) const noexcept {
    if (!plottable(v)) {
        return false;
    }
    const double eps = (max - min) * 1e-9;
    return v >= min - eps && v <= max + eps;
}

double ChartAxis::fraction(double v) const noexcept {
    const double lo = space(min);
    const double hi = space(max);
    if (!(hi > lo)) {
        return 0.0;
    }
    const double s = (scale == ChartAxisScale::Log && !(v > 0.0)) ? lo : space(v);
    const double t = snap(std::clamp((s - lo) / (hi - lo), 0.0, 1.0));
    return reversed ? 1.0 - t : t;
}

double ChartAxis::value_at(double f) const noexcept {
    const double t = std::clamp(reversed ? 1.0 - f : f, 0.0, 1.0);
    const double lo = space(min);
    const double hi = space(max);
    return from_space(lo + t * (hi - lo));
}

double ChartAxis::baseline() const noexcept {
    return scale == ChartAxisScale::Log ? min : std::clamp(0.0, min, max);
}

ChartAxis make_chart_axis(double lo, double hi, const ChartAxisInput& input) {
    const int ticks = std::clamp(input.tick_amount, 2, 20);
    return input.scale == ChartAxisScale::Log ? make_log(lo, hi, input, ticks)
                                              : make_linear(lo, hi, input, ticks);
}

std::vector<double> chart_log_ticks(double min, double max, double base, int target) {
    std::vector<double> out;
    if (!(std::isfinite(min) && std::isfinite(max) && min > 0.0 && max > min)) {
        return out;
    }
    base = valid_base(base);
    target = std::max(target, 2);
    const double slack = 1e-9;
    const auto inside = [&](double v) {
        return v >= min * (1.0 - slack) && v <= max * (1.0 + slack);
    };
    const int e_lo = static_cast<int>(std::ceil(log_in(min, base) - slack));
    const int e_hi = static_cast<int>(std::floor(log_in(max, base) + slack));
    const int decades = e_hi - e_lo;
    const bool ten = base == 10.0;
    std::vector<double> mantissas{1.0};
    if (ten && decades <= 2) {
        mantissas = {1.0, 2.0, 5.0};
    }
    int stride = 1;
    if (decades + 1 > target) {
        stride = (decades + target) / target; // ceil((decades + 1) / target)
        mantissas = {1.0};
    }
    const int first = stride == 1 ? e_lo - 1 : e_lo;
    for (int e = first; e <= e_hi; e += stride) {
        for (const double m : mantissas) {
            const double v = m * int_pow(base, e);
            if (inside(v)) {
                out.push_back(v);
            }
        }
    }
    if (out.empty() && ten) {
        for (int e = e_lo - 1; e <= e_hi; ++e) {
            for (int m = 1; m <= 9; ++m) {
                const double v = static_cast<double>(m) * int_pow(base, e);
                if (inside(v)) {
                    out.push_back(v);
                }
            }
        }
    }
    if (out.empty()) {
        out = {min, max};
    }
    std::ranges::sort(out);
    out.erase(std::ranges::unique(out).begin(), out.end());
    return out;
}

} // namespace tessera::ui::chart
