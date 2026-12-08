// SPDX-License-Identifier: MIT
//
// Hatch inside a convex outline and inside a sector (chart_pattern.hpp).

#include "chart_pattern_internal.hpp"

namespace tessera::ui::chart {

using namespace pattern_detail;

ChartHatch hatch_convex(std::span<const PointF> poly, const ChartPatternStyle& style,
                        PointF origin) {
    ChartHatch out;
    if (poly.size() < 3 || !finite_origin(origin)) {
        return out;
    }
    float x0 = poly[0].x;
    float x1 = x0;
    float y0 = poly[0].y;
    float y1 = y0;
    for (const PointF& p : poly) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) {
            return out;
        }
        x0 = std::min(x0, p.x);
        x1 = std::max(x1, p.x);
        y0 = std::min(y0, p.y);
        y1 = std::max(y1, p.y);
    }
    const Rect box{x0, y0, x1 - x0, y1 - y0};
    if (!(box.width > 0.0f) || !(box.height > 0.0f)) {
        return out;
    }
    auto edge_side = [&](std::size_t i, PointF q) {
        const PointF a = poly[i];
        const PointF b = poly[(i + 1) % poly.size()];
        return (static_cast<double>(b.x) - a.x) * (static_cast<double>(q.y) - a.y) -
               (static_cast<double>(b.y) - a.y) * (static_cast<double>(q.x) - a.x);
    };
    if (is_lines(style.kind)) {
        hatch_lines(box, style, origin, out,
                    [&](Intervals& set, double px, double py, const LineFamily& f) {
                        for (std::size_t i = 0; i < poly.size() && !set.empty(); ++i) {
                            const PointF a = poly[i];
                            const PointF b = poly[(i + 1) % poly.size()];
                            const double ex = static_cast<double>(b.x) - a.x;
                            const double ey = static_cast<double>(b.y) - a.y;
                            const auto hp =
                                half_line(ex * (py - a.y) - ey * (px - a.x), ex * f.ty - ey * f.tx);
                            if (!hp) {
                                set.clear();
                                return;
                            }
                            intersect(set, hp->first, hp->second);
                        }
                    });
        return out;
    }
    grid_cells(box, style, origin, [&](PointF c, float size) {
        std::vector<PointF> clipped = element_polygon(style.kind, c, size);
        for (std::size_t i = 0; i < poly.size() && !clipped.empty(); ++i) {
            std::vector<PointF> next;
            for (std::size_t k = 0; k < clipped.size(); ++k) {
                const PointF cur = clipped[k];
                const PointF prev = clipped[(k + clipped.size() - 1) % clipped.size()];
                const double sc = edge_side(i, cur);
                const double sp = edge_side(i, prev);
                if ((sc >= 0.0) != (sp >= 0.0)) {
                    const double t = sp / (sp - sc);
                    next.push_back({static_cast<float>(prev.x + (cur.x - prev.x) * t),
                                    static_cast<float>(prev.y + (cur.y - prev.y) * t)});
                }
                if (sc >= 0.0) {
                    next.push_back(cur);
                }
            }
            clipped = std::move(next);
        }
        if (clipped.size() < 3) {
            return false;
        }
        out.polygons.push_back(std::move(clipped));
        return true;
    });
    return out;
}

ChartHatch hatch_sector(const ChartSector& s, const ChartPatternStyle& style, PointF origin) {
    ChartHatch out;
    if (!(s.outer_radius > 0.0f) || !std::isfinite(s.outer_radius) || !finite_origin(origin) ||
        !std::isfinite(s.center.x) || !std::isfinite(s.center.y) || !std::isfinite(s.start_angle) ||
        !std::isfinite(s.end_angle)) {
        return out;
    }
    const Rect box{s.center.x - s.outer_radius, s.center.y - s.outer_radius, 2.0f * s.outer_radius,
                   2.0f * s.outer_radius};
    if (!is_lines(style.kind)) {
        grid_cells(box, style, origin, [&](PointF c, float size) {
            const std::vector<PointF> poly = element_polygon(style.kind, c, size);
            if (!std::ranges::all_of(poly, [&](PointF p) { return point_in_sector(s, p); })) {
                return false;
            }
            out.polygons.push_back(poly);
            return true;
        });
        return out;
    }
    const double sweep = std::fabs(static_cast<double>(s.end_angle) - s.start_angle);
    const double a0 = std::min(s.start_angle, s.end_angle);
    const double a1 = a0 + sweep;
    const double u0x = std::cos(a0);
    const double u0y = std::sin(a0);
    const double u1x = std::cos(a1);
    const double u1y = std::sin(a1);
    const double inner =
        std::clamp(static_cast<double>(s.inner_radius), 0.0, static_cast<double>(s.outer_radius));
    hatch_lines(
        box, style, origin, out, [&](Intervals& set, double px, double py, const LineFamily& f) {
            const double wx = px - s.center.x;
            const double wy = py - s.center.y;
            if (const auto disc = disc_interval(wx, wy, f.tx, f.ty, s.outer_radius)) {
                intersect(set, disc->first, disc->second);
            } else {
                set.clear();
                return;
            }
            if (inner > 0.0) {
                if (const auto hole = disc_interval(wx, wy, f.tx, f.ty, inner)) {
                    subtract(set, hole->first, hole->second);
                }
            }
            if (sweep >= 2.0 * kPi - 1e-9) {
                return;
            }
            // cross(a, q) with q = w + t s is (cross(a, w)) + s cross(a, t).
            auto cross = [](double ax, double ay, double bx, double by) {
                return ax * by - ay * bx;
            };
            if (sweep <= kPi) {
                // The wedge is the half plane left of u0 and right of u1.
                for (const auto& hp :
                     {half_line(cross(u0x, u0y, wx, wy), cross(u0x, u0y, f.tx, f.ty)),
                      half_line(cross(wx, wy, u1x, u1y), cross(f.tx, f.ty, u1x, u1y))}) {
                    if (!hp) {
                        set.clear();
                        return;
                    }
                    intersect(set, hp->first, hp->second);
                }
            } else {
                // The wedge is larger than a half plane: remove the empty wedge from u1 round to
                // u0.
                const auto a = half_line(cross(u1x, u1y, wx, wy), cross(u1x, u1y, f.tx, f.ty));
                const auto b = half_line(cross(wx, wy, u0x, u0y), cross(f.tx, f.ty, u0x, u0y));
                if (a && b) {
                    const double lo = std::max(a->first, b->first);
                    const double hi = std::min(a->second, b->second);
                    if (hi > lo) {
                        subtract(set, lo, hi);
                    }
                }
            }
        });
    return out;
}

} // namespace tessera::ui::chart
