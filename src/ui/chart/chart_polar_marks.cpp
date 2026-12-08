// SPDX-License-Identifier: MIT
//
// Tween records, hit model and bounds of the polar marks. See chart_polar.hpp.

#include "chart_polar_internal.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"

namespace tessera::ui::chart {

using detail::polar_point;
using rendering::path::PointF;
using rendering::rhi::Rect;

namespace {

std::size_t mark_key(const PolarMark& m) noexcept {
    return options_chart_key(m.series, m.index);
}

} // namespace

std::vector<ChartTweenRecord> polar_records(const PolarLayout& layout) {
    std::vector<ChartTweenRecord> out;
    out.reserve(layout.marks.size());
    for (const PolarMark& m : layout.marks) {
        ChartTweenRecord r;
        r.key = mark_key(m);
        switch (m.kind) {
        case PolarMarkKind::Ring:
        case PolarMarkKind::Arc:
            r.start_angle = m.a0;
            r.end_angle = m.a1;
            break;
        case PolarMarkKind::Wedge:
            r.start_angle = m.a0;
            r.end_angle = m.a1;
            r.radius = m.r_out;
            break;
        case PolarMarkKind::Vertex:
            r.start_angle = r.end_angle = m.a0;
            r.radius = m.r_out;
            break;
        case PolarMarkKind::Segment:
            r.rect = m.rect;
            r.radius = m.bottom_half;
            break;
        }
        out.push_back(r);
    }
    return out;
}

ChartTweenBaseline polar_baseline(const PolarLayout& layout) {
    // Segments unfold sideways from their centre line; the other kinds ignore the baseline.
    return {ChartGrowAxis::Horizontal, layout.center.x};
}

void apply_polar_records(const PolarLayout& layout, std::span<const ChartTweenRecord> records,
                         std::vector<PolarMark>& out) {
    out.assign(layout.marks.begin(), layout.marks.end());
    for (std::size_t i = 0; i < out.size(); ++i) {
        PolarMark& m = out[i];
        const std::size_t key = mark_key(m);
        const ChartTweenRecord* rec =
            i < records.size() && records[i].key == key ? &records[i] : nullptr;
        if (rec == nullptr) {
            for (const ChartTweenRecord& r : records) {
                if (r.key == key) {
                    rec = &r;
                    break;
                }
            }
        }
        if (rec == nullptr) {
            continue;
        }
        m.opacity = rec->opacity;
        m.emphasis = rec->emphasis;
        switch (m.kind) {
        case PolarMarkKind::Ring:
        case PolarMarkKind::Arc:
            m.a0 = rec->start_angle;
            m.a1 = rec->end_angle;
            break;
        case PolarMarkKind::Wedge:
            m.a0 = rec->start_angle;
            m.a1 = rec->end_angle;
            m.r_out = rec->radius;
            break;
        case PolarMarkKind::Vertex:
            m.r_out = rec->radius;
            break;
        case PolarMarkKind::Segment:
            m.rect = rec->rect;
            m.bottom_half = rec->radius;
            break;
        }
    }
}

namespace {

// The angle of `p` from `a0` going clockwise, in [0, 2 pi).
float sweep_from(float a0, float angle) noexcept {
    float d = std::fmod(angle - a0, kPolarTwoPi);
    if (d < 0.0f) {
        d += kPolarTwoPi;
    }
    return d;
}

bool in_trapezoid(const PolarMark& m, PointF p) noexcept {
    if (!(m.rect.height > 0.0f)) {
        return false;
    }
    const float cx = m.rect.x + 0.5f * m.rect.width;
    const float t = (p.y - m.rect.y) / m.rect.height;
    if (t < 0.0f || t > 1.0f) {
        return false;
    }
    const float half = 0.5f * m.rect.width + (m.bottom_half - 0.5f * m.rect.width) * t;
    return std::fabs(p.x - cx) <= half;
}

} // namespace

std::optional<std::size_t> polar_hit(const PolarLayout& layout, std::span<const PolarMark> marks,
                                     PointF point, float radar_reach) noexcept {
    const float dx = point.x - layout.center.x;
    const float dy = point.y - layout.center.y;
    const float dist = std::sqrt(dx * dx + dy * dy);
    const float angle = std::atan2(dy, dx);
    std::optional<std::size_t> best;
    float best_d = radar_reach;
    for (std::size_t i = 0; i < marks.size(); ++i) {
        const PolarMark& m = marks[i];
        if (m.hidden) {
            continue;
        }
        switch (m.kind) {
        case PolarMarkKind::Ring:
        case PolarMarkKind::Arc:
            if (dist >= m.r_in && dist <= m.r_out &&
                sweep_from(std::min(layout.start_angle, layout.end_angle), angle) <=
                    std::fabs(layout.end_angle - layout.start_angle) + 1e-4f) {
                return i;
            }
            break;
        case PolarMarkKind::Wedge:
            if (m.r_out > 0.0f && dist <= m.r_out &&
                sweep_from(std::min(m.a0, m.a1), angle) <= std::fabs(m.a1 - m.a0)) {
                return i;
            }
            break;
        case PolarMarkKind::Vertex: {
            const PointF v = polar_point(layout.center, m.r_out, m.a0);
            const float d = std::hypot(point.x - v.x, point.y - v.y);
            if (d <= best_d) {
                best_d = d;
                best = i;
            }
            break;
        }
        case PolarMarkKind::Segment:
            if (in_trapezoid(m, point)) {
                return i;
            }
            break;
        }
    }
    return best;
}

Rect polar_mark_bounds(const PolarLayout& layout, const PolarMark& m) noexcept {
    if (m.hidden) {
        return {};
    }
    switch (m.kind) {
    case PolarMarkKind::Ring:
    case PolarMarkKind::Arc:
    case PolarMarkKind::Wedge: {
        if (!(m.r_out > 0.0f)) {
            return {};
        }
        const detail::PolarUnitBox b = detail::polar_arc_box(m.a0, m.a1, m.r_in / m.r_out);
        return {layout.center.x + m.r_out * b.x0, layout.center.y + m.r_out * b.y0,
                m.r_out * (b.x1 - b.x0), m.r_out * (b.y1 - b.y0)};
    }
    case PolarMarkKind::Vertex:
        return {m.anchor.x - 4.0f, m.anchor.y - 4.0f, 8.0f, 8.0f};
    case PolarMarkKind::Segment: {
        const float half = std::max(0.5f * m.rect.width, m.bottom_half);
        return {m.rect.x + 0.5f * m.rect.width - half, m.rect.y, 2.0f * half, m.rect.height};
    }
    }
    return {};
}

} // namespace tessera::ui::chart
