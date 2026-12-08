// SPDX-License-Identifier: MIT

#include "chart_pattern_internal.hpp"

namespace tessera::ui::chart {
namespace {

using namespace pattern_detail;

constexpr std::array<std::pair<ChartPatternKind, std::string_view>, 5> kNames{{
    {ChartPatternKind::VerticalLines, "verticalLines"},
    {ChartPatternKind::HorizontalLines, "horizontalLines"},
    {ChartPatternKind::SlantedLines, "slantedLines"},
    {ChartPatternKind::Squares, "squares"},
    {ChartPatternKind::Circles, "circles"},
}};

// Sutherland-Hodgman against an axis-aligned rectangle (convex).
std::vector<PointF> clip_to_rect(std::vector<PointF> poly, const Rect& r) {
    auto pass = [&poly](auto inside, auto cut) {
        std::vector<PointF> out;
        for (std::size_t i = 0; i < poly.size(); ++i) {
            const PointF cur = poly[i];
            const PointF prev = poly[(i + poly.size() - 1) % poly.size()];
            if (inside(cur) != inside(prev)) {
                out.push_back(cut(prev, cur));
            }
            if (inside(cur)) {
                out.push_back(cur);
            }
        }
        poly = std::move(out);
    };
    auto cut_x = [](float x) {
        return [x](PointF a, PointF b) {
            const float t = (x - a.x) / (b.x - a.x);
            return PointF{x, a.y + (b.y - a.y) * t};
        };
    };
    auto cut_y = [](float y) {
        return [y](PointF a, PointF b) {
            const float t = (y - a.y) / (b.y - a.y);
            return PointF{a.x + (b.x - a.x) * t, y};
        };
    };
    const float x1 = r.x + r.width;
    const float y1 = r.y + r.height;
    pass([&](PointF p) { return p.x >= r.x; }, cut_x(r.x));
    if (!poly.empty()) {
        pass([&](PointF p) { return p.x <= x1; }, cut_x(x1));
    }
    if (!poly.empty()) {
        pass([&](PointF p) { return p.y >= r.y; }, cut_y(r.y));
    }
    if (!poly.empty()) {
        pass([&](PointF p) { return p.y <= y1; }, cut_y(y1));
    }
    return poly.size() < 3 ? std::vector<PointF>{} : poly;
}

} // namespace

std::string_view chart_pattern_name(ChartPatternKind kind) noexcept {
    for (const auto& [value, name] : kNames) {
        if (value == kind) {
            return name;
        }
    }
    return "slantedLines";
}

std::optional<ChartPatternKind> chart_pattern_from_name(std::string_view name) noexcept {
    for (const auto& [value, text] : kNames) {
        if (text == name) {
            return value;
        }
    }
    return std::nullopt;
}

bool point_in_sector(const ChartSector& s, PointF p) noexcept {
    const double wx = static_cast<double>(p.x) - s.center.x;
    const double wy = static_cast<double>(p.y) - s.center.y;
    const double r2 = wx * wx + wy * wy;
    constexpr double kTol = 1e-3;
    const double ro = static_cast<double>(s.outer_radius) + kTol;
    const double ri = static_cast<double>(s.inner_radius) - kTol;
    if (r2 > ro * ro || (ri > 0.0 && r2 < ri * ri)) {
        return false;
    }
    const double sweep = std::fabs(static_cast<double>(s.end_angle) - s.start_angle);
    if (sweep >= 2.0 * kPi - 1e-9 || r2 < kTol * kTol) {
        return true;
    }
    const double a0 = std::min(s.start_angle, s.end_angle);
    double rel = std::atan2(wy, wx) - a0;
    rel = std::fmod(rel, 2.0 * kPi);
    if (rel < 0.0) {
        rel += 2.0 * kPi;
    }
    const double slack = kTol / std::max(std::sqrt(r2), kTol);
    return rel <= sweep + slack || rel >= 2.0 * kPi - slack;
}

ChartHatch hatch_rect(const Rect& rect, const ChartPatternStyle& style, PointF origin) {
    ChartHatch out;
    if (!(rect.width > 0.0f) || !(rect.height > 0.0f) || !finite_origin(origin) ||
        !std::isfinite(rect.x) || !std::isfinite(rect.y)) {
        return out;
    }
    if (is_lines(style.kind)) {
        hatch_lines(rect, style, origin, out,
                    [&](Intervals& set, double px, double py, const LineFamily& f) {
                        auto slab = [&](double c0, double cd, double lo, double hi) {
                            if (std::fabs(cd) < kEps) {
                                // A line along an edge is not inside: it would be half outside the
                                // shape.
                                if (c0 <= lo + kEps || c0 >= hi - kEps) {
                                    set.clear();
                                }
                                return;
                            }
                            const double a = (lo - c0) / cd;
                            const double b = (hi - c0) / cd;
                            intersect(set, std::min(a, b), std::max(a, b));
                        };
                        slab(px, f.tx, rect.x, rect.x + rect.width);
                        slab(py, f.ty, rect.y, rect.y + rect.height);
                    });
        return out;
    }
    grid_cells(rect, style, origin, [&](PointF c, float size) {
        std::vector<PointF> poly = clip_to_rect(element_polygon(style.kind, c, size), rect);
        if (poly.empty()) {
            return false;
        }
        out.polygons.push_back(std::move(poly));
        return true;
    });
    return out;
}

std::vector<path::PathShape> hatch_shapes(const ChartHatch& hatch, path::Rgba8 color) {
    std::vector<path::PathShape> shapes;
    if (!hatch.lines.empty() && hatch.line_width > 0.0f) {
        path::PathShape lines;
        for (const ChartHatchLine& l : hatch.lines) {
            lines.path.segments.push_back({path::SegmentKind::move_to, l.a, {}, {}});
            lines.path.segments.push_back({path::SegmentKind::line_to, l.b, {}, {}});
        }
        path::StrokeStyle stroke;
        stroke.color = color;
        stroke.width = hatch.line_width;
        stroke.cap = path::LineCap::butt;
        lines.paint.stroke = stroke;
        shapes.push_back(std::move(lines));
    }
    if (!hatch.polygons.empty()) {
        path::PathShape fill;
        fill.paint.fill = color;
        for (const std::vector<PointF>& poly : hatch.polygons) {
            bool first = true;
            for (const PointF& p : poly) {
                fill.path.segments.push_back(
                    {first ? path::SegmentKind::move_to : path::SegmentKind::line_to, p, {}, {}});
                first = false;
            }
            fill.path.segments.push_back({path::SegmentKind::close, {}, {}, {}});
        }
        shapes.push_back(std::move(fill));
    }
    return shapes;
}

} // namespace tessera::ui::chart
