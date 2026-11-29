// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_pie.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

namespace {

constexpr float kQuarter = 1.57079632679489661923f;
constexpr float kFullEpsilon = 1e-4f;

float clean(float v) noexcept {
    return (std::isfinite(v) && v > 0.0f) ? v : 0.0f;
}

float inner_of(const PieGeometry& g) noexcept {
    return std::clamp(g.inner_radius, 0.0f, std::max(g.outer_radius - 0.0001f, 0.0f));
}

path::PointF at(const PieGeometry& g, float r, float angle) noexcept {
    return {g.center.x + r * std::cos(angle), g.center.y + r * std::sin(angle)};
}

// Appends cubic arcs from a0 to a1 (signed) at radius r; the current point is already at a0.
void arc_to(const PieGeometry& g, float r, float a0, float a1, path::Path& out) {
    const float total = a1 - a0;
    const auto pieces = static_cast<int>(std::ceil(std::fabs(total) / kQuarter - 1e-5f));
    if (pieces <= 0) {
        return;
    }
    const float d = total / static_cast<float>(pieces);
    const float k = 4.0f / 3.0f * std::tan(d / 4.0f) * r;
    for (int i = 0; i < pieces; ++i) {
        const float a = a0 + d * static_cast<float>(i);
        const float b = (i + 1 == pieces) ? a1 : a + d;
        const path::PointF from = at(g, r, a);
        const path::PointF to = at(g, r, b);
        out.segments.push_back({path::SegmentKind::cubic_to,
                                {from.x - k * std::sin(a), from.y + k * std::cos(a)},
                                {to.x + k * std::sin(b), to.y - k * std::cos(b)},
                                to});
    }
}

} // namespace

std::size_t compute_pie_slices(std::span<const float> values, const PieGeometry& geometry,
                               std::span<PieSlice> out) noexcept {
    const std::size_t n = std::min(values.size(), out.size());
    double total = 0.0;
    std::size_t nonzero = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const float v = clean(values[i]);
        total += v;
        nonzero += v > 0.0f ? 1U : 0U;
    }
    const float dir = geometry.clockwise ? 1.0f : -1.0f;
    const float gap = nonzero > 1 ? std::max(geometry.gap, 0.0f) : 0.0f;
    double cumulative = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const float v = clean(values[i]);
        PieSlice s;
        s.fraction = total > 0.0 ? static_cast<float>(v / total) : 0.0f;
        const float sweep = s.fraction * kPieTwoPi;
        const float begin =
            geometry.start_angle +
            dir * static_cast<float>(cumulative / (total > 0.0 ? total : 1.0)) * kPieTwoPi;
        s.raw_start = begin;
        s.raw_end = begin + dir * sweep;
        // A slice narrower than two gaps collapses to its midpoint rather than inverting.
        const float trim = std::min(gap, 0.5f * sweep);
        s.start = begin + dir * trim;
        s.end = begin + dir * (sweep - trim);
        if (sweep <= 0.0f) {
            s.start = s.end = s.raw_end = begin;
        }
        out[i] = s;
        cumulative += v;
    }
    return n;
}

void build_pie_slice_path(const PieGeometry& g, const PieSlice& slice, path::Path& out) {
    out.segments.clear();
    out.fill_rule = path::FillRule::even_odd;
    const float sweep = slice.end - slice.start;
    if (std::fabs(sweep) <= 0.0f || !(g.outer_radius > 0.0f)) {
        return;
    }
    const float inner = inner_of(g);
    const bool full = std::fabs(sweep) >= kPieTwoPi - kFullEpsilon;
    const float a0 = slice.start;
    const float a1 = full ? a0 + (sweep > 0.0f ? kPieTwoPi : -kPieTwoPi) : slice.end;
    const auto move = [&](path::PointF p) {
        out.segments.push_back({path::SegmentKind::move_to, p, {}, {}});
    };
    move(at(g, g.outer_radius, a0));
    arc_to(g, g.outer_radius, a0, a1, out);
    if (full) {
        out.segments.push_back({path::SegmentKind::close, {}, {}, {}});
        if (inner > 0.0f) {
            move(at(g, inner, a0));
            arc_to(g, inner, a0, a1, out);
            out.segments.push_back({path::SegmentKind::close, {}, {}, {}});
        }
        return;
    }
    if (inner > 0.0f) {
        out.segments.push_back({path::SegmentKind::line_to, at(g, inner, a1), {}, {}});
        arc_to(g, inner, a1, a0, out);
    } else {
        out.segments.push_back({path::SegmentKind::line_to, g.center, {}, {}});
    }
    out.segments.push_back({path::SegmentKind::close, {}, {}, {}});
}

std::optional<std::size_t> pie_slice_at(const PieGeometry& g, std::span<const PieSlice> slices,
                                        path::PointF point) noexcept {
    const float dx = point.x - g.center.x;
    const float dy = point.y - g.center.y;
    const float r = std::sqrt(dx * dx + dy * dy);
    if (r > g.outer_radius || r < inner_of(g)) {
        return std::nullopt;
    }
    const float dir = g.clockwise ? 1.0f : -1.0f;
    float rel = dir * (std::atan2(dy, dx) - g.start_angle);
    rel = std::fmod(rel, kPieTwoPi);
    if (rel < 0.0f) {
        rel += kPieTwoPi;
    }
    for (std::size_t i = 0; i < slices.size(); ++i) {
        const float lo = dir * (slices[i].raw_start - g.start_angle);
        const float hi = dir * (slices[i].raw_end - g.start_angle);
        if (hi > lo && rel >= lo && rel < hi) {
            return i;
        }
    }
    return std::nullopt;
}

} // namespace tessera::ui::chart
