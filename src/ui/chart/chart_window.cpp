// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_window.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tessera::ui::chart {

namespace {

constexpr double kEps = 1e-9;

bool is_category(ChartType t) noexcept {
    return t == ChartType::Bar || t == ChartType::Line || t == ChartType::Area;
}

bool includes_zero(const ChartSpec& spec) noexcept {
    return spec.type == ChartType::Bar || spec.type == ChartType::Area;
}

struct Extent {
    double lo = std::numeric_limits<double>::infinity();
    double hi = -std::numeric_limits<double>::infinity();
    void add(double v) noexcept {
        if (std::isfinite(v)) {
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
    }
    [[nodiscard]] bool empty() const noexcept {
        return lo > hi;
    }
};

std::size_t category_count(const ChartSpec& spec) noexcept {
    std::size_t n = 0;
    for (const ChartSeriesSpec& s : spec.series) {
        n = std::max(n, s.data.size());
    }
    return n;
}

// Value extent of the categories [a, b), stack aware.
Extent value_extent(const ChartSpec& spec, std::size_t a, std::size_t b) {
    Extent e;
    const bool stacked = spec.type == ChartType::Bar && spec.options.bar.stacked;
    for (std::size_t c = a; c < b; ++c) {
        double pos = 0.0;
        double neg = 0.0;
        for (const ChartSeriesSpec& s : spec.series) {
            if (c >= s.data.size() || !std::isfinite(s.data[c])) {
                continue;
            }
            if (stacked) {
                (s.data[c] >= 0.0 ? pos : neg) += s.data[c];
            } else {
                e.add(s.data[c]);
            }
        }
        if (stacked) {
            e.add(pos);
            e.add(neg);
        }
    }
    return e;
}

ChartWindow widen(double lo, double hi) noexcept {
    if (!(hi - lo > 0.0)) {
        const double mid = std::isfinite(lo) ? lo : 0.0;
        return {mid - 0.5, mid + 0.5};
    }
    return {lo, hi};
}

bool same(const ChartWindow& a, const ChartWindow& b) noexcept {
    const double tol = std::max(b.span(), 1e-12) * kEps;
    return std::fabs(a.lo - b.lo) <= tol && std::fabs(a.hi - b.hi) <= tol;
}

} // namespace

ChartDomain chart_domain(const ChartSpec& spec) {
    ChartDomain d;
    const ChartOptions& o = spec.options;
    if (is_category(spec.type)) {
        const std::size_t n = category_count(spec);
        d.x = {0.0, static_cast<double>(std::max<std::size_t>(n, 1))};
        Extent e = value_extent(spec, 0, n);
        if (includes_zero(spec)) {
            e.add(0.0);
        }
        d.y = e.empty() ? ChartWindow{0.0, 1.0} : widen(e.lo, e.hi);
    } else {
        Extent ex;
        Extent ey;
        for (const ChartSeriesSpec& s : spec.series) {
            for (const ChartScatterPoint& p : s.points) {
                if (std::isfinite(p.x) && std::isfinite(p.y)) {
                    ex.add(p.x);
                    ey.add(p.y);
                }
            }
        }
        d.x = ex.empty() ? ChartWindow{0.0, 1.0} : widen(ex.lo, ex.hi);
        d.y = ey.empty() ? ChartWindow{0.0, 1.0} : widen(ey.lo, ey.hi);
        if (o.xaxis.min && o.xaxis.max) {
            d.x = widen(*o.xaxis.min, *o.xaxis.max);
        }
    }
    if (o.yaxis.min && o.yaxis.max) {
        d.y = widen(*o.yaxis.min, *o.yaxis.max);
    }
    return d;
}

ChartWindowedSpec apply_chart_window(const ChartSpec& spec, const ChartDomain& full,
                                     const ChartWindow& x, const ChartWindow& y, bool auto_scale) {
    ChartWindowedSpec out;
    out.spec = spec;
    ChartOptions& o = out.spec.options;
    const bool x_full = same(x, full.x);
    const bool y_full = same(y, full.y);
    if (is_category(spec.type)) {
        const std::size_t n = category_count(spec);
        std::size_t a = 0;
        std::size_t b = n;
        if (!x_full) {
            a = static_cast<std::size_t>(
                std::clamp(std::floor(x.lo + kEps), 0.0, static_cast<double>(n)));
            b = static_cast<std::size_t>(
                std::clamp(std::ceil(x.hi - kEps), 0.0, static_cast<double>(n)));
            if (b <= a) {
                b = std::min(a + 1, n);
                a = b > 0 ? b - 1 : 0;
            }
            for (ChartSeriesSpec& s : out.spec.series) {
                const std::size_t lo = std::min(a, s.data.size());
                const std::size_t hi = std::min(b, s.data.size());
                s.data = std::vector<double>(s.data.begin() + static_cast<std::ptrdiff_t>(lo),
                                             s.data.begin() + static_cast<std::ptrdiff_t>(hi));
            }
            auto& cats = o.xaxis.categories;
            const std::size_t clo = std::min(a, cats.size());
            const std::size_t chi = std::min(b, cats.size());
            cats = std::vector<std::string>(cats.begin() + static_cast<std::ptrdiff_t>(clo),
                                            cats.begin() + static_cast<std::ptrdiff_t>(chi));
            out.category_offset = a;
        }
        if (auto_scale) {
            Extent e = value_extent(spec, a, b);
            if (includes_zero(spec)) {
                e.add(0.0);
            }
            if (!e.empty()) {
                const ChartWindow w = widen(e.lo, e.hi);
                const double pad = w.span() * 0.05;
                o.yaxis.min = includes_zero(spec) && w.lo >= 0.0 ? 0.0 : w.lo - pad;
                o.yaxis.max = w.hi + pad;
            }
        } else if (!y_full) {
            o.yaxis.min = y.lo;
            o.yaxis.max = y.hi;
        }
        return out;
    }
    if (!x_full) {
        o.xaxis.min = x.lo;
        o.xaxis.max = x.hi;
    }
    if (auto_scale) {
        Extent e;
        for (const ChartSeriesSpec& s : spec.series) {
            for (const ChartScatterPoint& p : s.points) {
                if (std::isfinite(p.x) && p.x >= x.lo && p.x <= x.hi) {
                    e.add(p.y);
                }
            }
        }
        if (!e.empty()) {
            const ChartWindow w = widen(e.lo, e.hi);
            o.yaxis.min = w.lo - w.span() * 0.05;
            o.yaxis.max = w.hi + w.span() * 0.05;
        }
    } else if (!y_full) {
        o.yaxis.min = y.lo;
        o.yaxis.max = y.hi;
    }
    return out;
}

} // namespace tessera::ui::chart
