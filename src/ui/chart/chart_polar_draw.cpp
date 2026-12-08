// SPDX-License-Identifier: MIT
//
// Path drawing of the polar chart group. See chart_polar_draw.hpp.

#include "chart_polar_internal.hpp"
#include "options_chart_internal.hpp"
#include "tessera/ui/chart/chart_curve.hpp"
#include "tessera/ui/chart/chart_gradient.hpp"
#include "tessera/ui/chart/chart_polar_draw.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::ui::chart {

using path::PathSegment;
using path::PointF;
using path::Rgba8;
using path::SegmentKind;

void append_arc(path::Path& out, PointF center, float r, float a0, float a1) {
    const float sweep = a1 - a0;
    if (!(r > 0.0f) || !(std::fabs(sweep) > 1e-6f)) {
        return;
    }
    const int n =
        std::max(1, static_cast<int>(std::ceil(std::fabs(sweep) / (kPolarPi * 0.5f) - 1e-4f)));
    const float da = sweep / static_cast<float>(n);
    const float k = 4.0f / 3.0f * std::tan(da * 0.25f);
    for (int i = 0; i < n; ++i) {
        const float a = a0 + static_cast<float>(i) * da;
        const float b = a + da;
        const float ca = std::cos(a);
        const float sa = std::sin(a);
        const float cb = std::cos(b);
        const float sb = std::sin(b);
        const PointF p0{center.x + r * ca, center.y + r * sa};
        const PointF p3{center.x + r * cb, center.y + r * sb};
        out.segments.push_back({SegmentKind::cubic_to,
                                {p0.x - k * r * sa, p0.y + k * r * ca},
                                {p3.x + k * r * sb, p3.y - k * r * cb},
                                p3});
    }
}

namespace {

void move_to(path::Path& p, PointF a) {
    p.segments.push_back({SegmentKind::move_to, a, {}, {}});
}
void line_to(path::Path& p, PointF a) {
    p.segments.push_back({SegmentKind::line_to, a, {}, {}});
}
void close(path::Path& p) {
    p.segments.push_back({SegmentKind::close, {}, {}, {}});
}
PointF on(PointF c, float r, float a) {
    return detail::polar_point(c, r, a);
}

void append_polygon(path::Path& p, std::span<const PointF> pts) {
    if (pts.size() < 3) {
        return;
    }
    move_to(p, pts[0]);
    for (std::size_t i = 1; i < pts.size(); ++i) {
        line_to(p, pts[i]);
    }
    close(p);
}

void append_circle(path::Path& p, PointF c, float r) {
    move_to(p, on(c, r, 0.0f));
    append_arc(p, c, r, 0.0f, kPolarTwoPi);
    close(p);
}

} // namespace

void append_ring_segment(path::Path& out, PointF c, float r_in, float r_out, float a0, float a1,
                         bool rounded) {
    const float sweep = a1 - a0;
    if (!(r_out > 0.0f) || !(std::fabs(sweep) > 1e-5f)) {
        return;
    }
    r_in = std::clamp(r_in, 0.0f, r_out);
    const bool hole = r_in > 0.0f;
    if (std::fabs(sweep) >= kPolarTwoPi - 1e-3f) {
        out.fill_rule = hole ? path::FillRule::even_odd : path::FillRule::non_zero;
        append_circle(out, c, r_out);
        if (hole) {
            append_circle(out, c, r_in);
        }
        return;
    }
    out.fill_rule = path::FillRule::non_zero;
    const float t = r_out - r_in;
    const float rm = 0.5f * (r_in + r_out);
    if (!(rounded && hole && std::fabs(sweep) * rm > t)) {
        move_to(out, on(c, r_out, a0));
        append_arc(out, c, r_out, a0, a1);
        if (hole) {
            line_to(out, on(c, r_in, a1));
            append_arc(out, c, r_in, a1, a0);
        } else {
            line_to(out, c);
        }
        close(out);
        return;
    }
    const float h = 0.5f * t;
    const float dir = sweep > 0.0f ? 1.0f : -1.0f; // a mirrored (negative) sweep caps the other way
    const float d = dir * h / rm;                  // the caps' tips sit at a0 and a1
    const float b0 = a0 + d;
    const float b1 = a1 - d;
    move_to(out, on(c, r_out, b0));
    append_arc(out, c, r_out, b0, b1);
    append_arc(out, on(c, rm, b1), h, b1, b1 + dir * kPolarPi);
    append_arc(out, c, r_in, b1, b0);
    append_arc(out, on(c, rm, b0), h, b0 + dir * kPolarPi, b0 + dir * kPolarTwoPi);
    close(out);
}

std::vector<PointF> ring_segment_polygon(const ChartSector& s) {
    std::vector<PointF> pts;
    const float sweep = s.end_angle - s.start_angle;
    const int steps =
        std::max(2, static_cast<int>(std::ceil(std::fabs(sweep) / (kPolarPi / 60.0f))));
    pts.reserve(static_cast<std::size_t>(2 * steps + 2));
    for (int i = 0; i <= steps; ++i) {
        pts.push_back(
            on(s.center, s.outer_radius,
               s.start_angle + sweep * static_cast<float>(i) / static_cast<float>(steps)));
    }
    if (s.inner_radius > 0.0f) {
        for (int i = steps; i >= 0; --i) {
            pts.push_back(
                on(s.center, s.inner_radius,
                   s.start_angle + sweep * static_cast<float>(i) / static_cast<float>(steps)));
        }
    } else {
        pts.push_back(s.center);
    }
    return pts;
}

path::PathShape& PolarShapes::next() {
    if (used_ == pool_.size()) {
        pool_.emplace_back();
    }
    path::PathShape& s = pool_[used_++];
    s.path.segments.clear();
    s.path.fill_rule = path::FillRule::non_zero;
    s.paint = {};
    return s;
}

namespace {

constexpr float kRingGrowPx = 1.5f;
constexpr float kWedgeGrowPx = 4.0f;
constexpr float kSegmentGrowPx = 2.0f;
constexpr float kDim = 0.4f;
constexpr float kWedgeGap = 0.012f; // radians trimmed from each side of a polar area wedge

} // namespace

Rgba8 polar_mark_color(const ChartSpec& spec, const OptionsChartPalette& pal,
                       const PolarMark& m) noexcept {
    if (m.has_color) {
        return m.color;
    }
    if (pal.series.empty()) {
        return {128, 128, 128, 255};
    }
    const std::size_t i = polar_colors_by_point(spec.type) ? m.index : m.series;
    return pal.series[i % pal.series.size()];
}

Rgba8 polar_focus_color(const ChartSpec& spec) noexcept {
    return spec.options.theme.mode == ChartThemeMode::Dark ? Rgba8{240, 244, 250, 255}
                                                           : Rgba8{17, 24, 39, 255};
}

namespace {

float fill_opacity(const ChartSpec& spec) noexcept {
    if (spec.options.fill.opacity.has_value()) {
        return *spec.options.fill.opacity;
    }
    switch (spec.type) {
    case ChartType::Radar:
        return 0.25f;
    case ChartType::PolarArea:
        return 0.85f;
    default:
        return 1.0f;
    }
}

struct Ctx {
    PolarShapes& out;
    const ChartSpec& spec;
    const OptionsChartPalette& pal;
    const PolarLayout& layout;
    float scale;
    PointF origin;
};

void fill_polygon(Ctx& c, std::span<const PointF> poly, Rgba8 color) {
    const ChartFillOptions& f = c.spec.options.fill;
    if (poly.size() < 3 || color.a == 0) {
        return;
    }
    if (f.type == ChartFillType::Gradient) {
        ChartGradientSpec g;
        g.direction = f.gradient.direction;
        const float k = static_cast<float>(color.a) / 255.0f;
        g.from = color;
        g.from.a = static_cast<std::uint8_t>(std::lround(255.0f * k * f.gradient.opacity_from));
        g.to = f.gradient.to_color.value_or(color);
        g.to.a = static_cast<std::uint8_t>(std::lround(255.0f * k * f.gradient.opacity_to));
        for (const ChartGradientBand& band : gradient_bands(poly, g)) {
            path::PathShape& s = c.out.next();
            append_polygon(s.path, band.polygon);
            s.paint.fill = band.color;
        }
        return;
    }
    path::PathShape& s = c.out.next();
    append_polygon(s.path, poly);
    s.paint.fill = color;
}

void add_hatch(Ctx& c, const ChartHatch& hatch, Rgba8 color) {
    for (path::PathShape& s : hatch_shapes(hatch, color)) {
        c.out.next() = std::move(s);
    }
}

// A ring, arc or wedge, filled per options.fill.
void draw_sector(Ctx& c, const ChartSector& sector, Rgba8 color, bool rounded) {
    if (!(sector.outer_radius > 0.0f) ||
        !(std::fabs(sector.end_angle - sector.start_angle) > 1e-5f) || color.a == 0) {
        return;
    }
    const ChartFillOptions& f = c.spec.options.fill;
    if (f.type == ChartFillType::Gradient) {
        fill_polygon(c, ring_segment_polygon(sector), color);
        return;
    }
    path::PathShape& base = c.out.next();
    append_ring_segment(base.path, sector.center, sector.inner_radius, sector.outer_radius,
                        sector.start_angle, sector.end_angle, rounded);
    if (f.type == ChartFillType::Pattern) {
        base.paint.fill = detail::with_opacity(color, f.pattern_background);
        add_hatch(c, hatch_sector(sector, f.pattern, c.origin), color);
        return;
    }
    base.paint.fill = color;
}

void outline(Ctx& c, path::Path&& p, Rgba8 color) {
    path::PathShape& s = c.out.next();
    s.path = std::move(p);
    path::StrokeStyle st;
    st.color = color;
    st.width = 2.0f * c.scale;
    st.join = path::LineJoin::round;
    s.paint.stroke = st;
}

std::vector<PointF> trapezoid(const PolarMark& m, float grow) {
    const float cx = m.rect.x + 0.5f * m.rect.width;
    const float top = 0.5f * m.rect.width + grow;
    const float bottom = m.bottom_half + grow;
    std::vector<PointF> pts;
    pts.push_back({cx - top, m.rect.y});
    if (top > 0.0f) {
        pts.push_back({cx + top, m.rect.y});
    }
    pts.push_back({cx + bottom, m.rect.y + m.rect.height});
    if (bottom > 0.0f) {
        pts.push_back({cx - bottom, m.rect.y + m.rect.height});
    }
    return pts;
}

void guides(Ctx& c, const PolarLayout& l) {
    const ChartOptions& o = c.spec.options;
    for (const PolarTrack& t : l.tracks) {
        Rgba8 color = t.zone ? t.color : c.pal.axis;
        color = detail::with_opacity(color, t.zone ? std::max(o.polar.track_opacity * 1.6f, 0.3f)
                                                   : o.polar.track_opacity);
        path::PathShape& s = c.out.next();
        append_ring_segment(s.path, t.sector.center, t.sector.inner_radius, t.sector.outer_radius,
                            t.sector.start_angle, t.sector.end_angle,
                            o.polar.rounded_caps && !t.zone);
        s.paint.fill = color;
        if (s.path.segments.empty()) {
            c.out.drop_last();
        }
    }
    const auto stroke = [&](path::Path&& p) {
        path::PathShape& s = c.out.next();
        s.path = std::move(p);
        path::StrokeStyle st;
        // The cartesian grid colour is tuned for rules between bars; a ring needs more weight.
        st.color = c.pal.grid;
        st.color.a = static_cast<std::uint8_t>(std::min(255, 2 * static_cast<int>(st.color.a)));
        st.width = std::max(1.0f, c.scale);
        s.paint.stroke = st;
    };
    if (l.type == ChartType::PolarArea) {
        for (const float r : l.grid_radii) {
            path::Path p;
            append_circle(p, l.center, r);
            stroke(std::move(p));
        }
    } else if (l.type == ChartType::Radar) {
        const bool circular = o.polar.circular_grid;
        for (const float r : l.grid_radii) {
            path::Path p;
            if (circular) {
                append_circle(p, l.center, r);
            } else {
                std::vector<PointF> pts;
                for (const float a : l.spoke_angles) {
                    pts.push_back(on(l.center, r, a));
                }
                append_polygon(p, pts);
            }
            stroke(std::move(p));
        }
        path::Path spokes;
        for (const float a : l.spoke_angles) {
            move_to(spokes, l.center);
            line_to(spokes, on(l.center, l.outer_radius, a));
        }
        stroke(std::move(spokes));
    }
}

void draw_radar(Ctx& c, std::span<const PolarMark> marks, const std::vector<float>& emph,
                float strongest) {
    const PolarLayout& l = c.layout;
    const ChartOptions& o = c.spec.options;
    for (std::size_t s = 0; s < l.series_count; ++s) {
        if (l.spokes == 0 || (s + 1) * l.spokes > marks.size() || marks[s * l.spokes].hidden) {
            continue;
        }
        const std::span<const PolarMark> mine = marks.subspan(s * l.spokes, l.spokes);
        std::vector<PointF> pts;
        pts.reserve(l.spokes);
        for (const PolarMark& m : mine) {
            pts.push_back(on(l.center, m.r_out, m.a0));
        }
        const Rgba8 base = polar_mark_color(c.spec, c.pal, mine[0]);
        const float keep = mine[0].opacity * (1.0f - kDim * (strongest - emph[s]));
        if (o.polar.filled) {
            fill_polygon(c, pts, detail::with_opacity(base, fill_opacity(c.spec) * keep));
        }
        path::StrokeStyle st;
        st.color = detail::with_opacity(base, keep);
        st.width = o.stroke.width * c.scale + 1.5f * c.scale * emph[s];
        st.join = path::LineJoin::round;
        st.cap = o.stroke.cap;
        if (st.width > 0.0f) {
            const std::vector<float> dash = chart_dash_pattern(o.stroke.dash_array);
            if (dash.empty()) {
                path::PathShape& sh = c.out.next();
                append_polygon(sh.path, pts);
                sh.paint.stroke = st;
            } else {
                std::vector<PointF> closed = pts;
                closed.push_back(pts.front());
                path::PathShape& sh = c.out.next();
                for (const auto& piece : dash_polyline(closed, dash)) {
                    if (piece.size() < 2) {
                        continue;
                    }
                    move_to(sh.path, piece[0]);
                    for (std::size_t i = 1; i < piece.size(); ++i) {
                        line_to(sh.path, piece[i]);
                    }
                }
                sh.paint.stroke = st;
            }
        }
        for (const PolarMark& m : mine) {
            const float base_size = o.markers.size * c.scale;
            const float r = m.emphasis > 0.0f
                                ? std::max(base_size, 3.0f * c.scale) + 2.0f * c.scale * m.emphasis
                                : base_size;
            if (r <= 0.0f) {
                continue;
            }
            path::PathShape& sh = c.out.next();
            append_marker(sh.path, o.markers.shape, on(l.center, m.r_out, m.a0), r);
            sh.paint.fill = detail::with_opacity(base, keep);
        }
    }
}

} // namespace

void build_polar_shapes(PolarShapes& out, const ChartSpec& spec, const OptionsChartPalette& pal,
                        const PolarLayout& layout, std::span<const PolarMark> marks,
                        std::optional<std::size_t> focus, float scale) {
    out.reset();
    Ctx c{out, spec, pal, layout, scale > 0.0f ? scale : 1.0f, {layout.plot.x, layout.plot.y}};
    guides(c, layout);

    float strongest = 0.0f;
    std::vector<float> series_emphasis(std::max<std::size_t>(layout.series_count, 1), 0.0f);
    for (const PolarMark& m : marks) {
        strongest = std::max(strongest, m.emphasis);
        if (layout.type == ChartType::Radar && m.series < series_emphasis.size()) {
            series_emphasis[m.series] = std::max(series_emphasis[m.series], m.emphasis);
        }
    }
    if (layout.type == ChartType::Radar) {
        strongest = *std::ranges::max_element(series_emphasis);
        draw_radar(c, marks, series_emphasis, strongest);
    } else {
        const float base_opacity = fill_opacity(spec);
        for (const PolarMark& m : marks) {
            if (m.hidden) {
                continue;
            }
            const float keep = m.opacity * (1.0f - kDim * (strongest - m.emphasis)) * base_opacity;
            const Rgba8 color = detail::with_opacity(polar_mark_color(spec, pal, m), keep);
            switch (m.kind) {
            case PolarMarkKind::Ring:
            case PolarMarkKind::Arc: {
                const float g = kRingGrowPx * c.scale * m.emphasis;
                draw_sector(c, {layout.center, std::max(m.r_in - g, 0.0f), m.r_out + g, m.a0, m.a1},
                            color, spec.options.polar.rounded_caps);
                break;
            }
            case PolarMarkKind::Wedge: {
                const float sign = m.a1 >= m.a0 ? 1.0f : -1.0f;
                const float gap = sign * std::min(kWedgeGap, 0.25f * std::fabs(m.a1 - m.a0));
                draw_sector(c,
                            {layout.center, 0.0f, m.r_out + kWedgeGrowPx * c.scale * m.emphasis,
                             m.a0 + gap, m.a1 - gap},
                            color, false);
                break;
            }
            case PolarMarkKind::Segment: {
                if (!(m.rect.height > 0.0f)) {
                    break;
                }
                const std::vector<PointF> pts = trapezoid(m, kSegmentGrowPx * c.scale * m.emphasis);
                if (spec.options.fill.type == ChartFillType::Pattern) {
                    path::PathShape& base = c.out.next();
                    append_polygon(base.path, pts);
                    base.paint.fill =
                        detail::with_opacity(color, spec.options.fill.pattern_background);
                    add_hatch(c, hatch_convex(pts, spec.options.fill.pattern, c.origin), color);
                } else {
                    fill_polygon(c, pts, color);
                }
                break;
            }
            case PolarMarkKind::Vertex:
                break;
            }
        }
    }

    if (focus.has_value() && *focus < marks.size() && !marks[*focus].hidden) {
        const PolarMark& m = marks[*focus];
        path::Path p;
        switch (m.kind) {
        case PolarMarkKind::Ring:
        case PolarMarkKind::Arc:
        case PolarMarkKind::Wedge:
            append_ring_segment(p, layout.center, m.r_in, m.r_out, m.a0, m.a1,
                                m.kind != PolarMarkKind::Wedge && spec.options.polar.rounded_caps);
            break;
        case PolarMarkKind::Segment:
            append_polygon(p, trapezoid(m, 0.0f));
            break;
        case PolarMarkKind::Vertex:
            append_circle(p, on(layout.center, m.r_out, m.a0), 6.0f * c.scale);
            break;
        }
        if (!p.segments.empty()) {
            outline(c, std::move(p), polar_focus_color(spec));
        }
    }
}

} // namespace tessera::ui::chart
