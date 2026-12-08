// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_shape.hpp"
#include "tessera/ui/chart/gantt_draw.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

namespace tessera::ui::chart {

namespace {

namespace rhi = tessera::rendering::rhi;
using path::PathShape;
using path::PointF;
using path::Rgba8;

PathShape filled(path::Path p, Rgba8 color) {
    PathShape s;
    s.path = std::move(p);
    s.paint.fill = color;
    return s;
}

PathShape stroked(path::Path p, Rgba8 color, float width) {
    PathShape s;
    s.path = std::move(p);
    path::StrokeStyle stroke;
    stroke.color = color;
    stroke.width = width;
    s.paint.stroke = stroke;
    return s;
}

Rgba8 with_alpha(Rgba8 c, std::uint8_t alpha) {
    c.a = static_cast<std::uint8_t>((static_cast<unsigned>(c.a) * alpha + 127U) / 255U);
    return c;
}

void add_hatch(std::vector<PathShape>& out, const std::vector<PointF>& polygon,
               const GanttStyle& style, Rgba8 color) {
    const ChartHatch hatch = hatch_convex(polygon, style.hatch, PointF{0.0f, 0.0f});
    for (PathShape& shape : hatch_shapes(hatch, color)) {
        out.push_back(std::move(shape));
    }
}

void add_bar(std::vector<PathShape>& out, const GanttBar& bar, const GanttStyle& style) {
    const Rgba8 color = bar.critical ? style.critical : style.bar;
    const rhi::Rect& r = bar.rect;
    if (bar.milestone) {
        path::Path diamond;
        append_marker(diamond, ChartMarkerShape::Diamond,
                      {r.x + r.width * 0.5f, r.y + r.height * 0.5f}, r.width * 0.5f);
        out.push_back(filled(std::move(diamond), bar.critical ? style.critical : style.milestone));
        return;
    }
    const float radius = style.bar_radius;
    const float done = std::min(bar.progress.width, r.width);
    const bool all_done = done >= r.width - 0.001f;
    const bool none_done = done <= 0.0f;
    // The remaining part: the whole bar when nothing is done, else the part right of the progress.
    if (!all_done) {
        const rhi::Rect rest = none_done ? r : rhi::Rect{r.x + done, r.y, r.width - done, r.height};
        ChartCornerRadii radii{none_done ? radius : 0.0f, radius, radius,
                               none_done ? radius : 0.0f};
        radii = clamp_corner_radii(rest, radii);
        path::Path p;
        append_rounded_rect(p, rest, radii);
        out.push_back(filled(std::move(p), with_alpha(color, style.remaining_alpha)));
        if (style.hatch_remaining && rest.width > 2.0f) {
            add_hatch(out, rounded_rect_polygon(rest, radii), style, with_alpha(color, 140));
        }
    }
    if (!none_done) {
        const rhi::Rect part{r.x, r.y, done, r.height};
        const ChartCornerRadii radii = clamp_corner_radii(
            part, {radius, all_done ? radius : 0.0f, all_done ? radius : 0.0f, radius});
        path::Path p;
        append_rounded_rect(p, part, radii);
        out.push_back(filled(std::move(p), color));
    }
}

void add_route(std::vector<PathShape>& out, const GanttRoute& route, const GanttStyle& style) {
    const Rgba8 color = route.critical ? style.critical : style.arrow;
    const PointF tip = route.points.back();
    const float len = style.arrow_head;
    // The line stops at the arrowhead's base so the stroke does not poke through the tip.
    path::Path line;
    line.segments.push_back({path::SegmentKind::move_to, route.points.front(), {}, {}});
    for (std::size_t i = 1; i + 1 < route.points.size(); ++i) {
        line.segments.push_back({path::SegmentKind::line_to, route.points[i], {}, {}});
    }
    line.segments.push_back(
        {path::SegmentKind::line_to, PointF{tip.x - route.arrow_dir_x * len, tip.y}, {}, {}});
    out.push_back(stroked(std::move(line), color, style.arrow_width));
    path::Path head;
    head.segments.push_back({path::SegmentKind::move_to, tip, {}, {}});
    head.segments.push_back({path::SegmentKind::line_to,
                             PointF{tip.x - route.arrow_dir_x * len, tip.y - len * 0.5f},
                             {},
                             {}});
    head.segments.push_back({path::SegmentKind::line_to,
                             PointF{tip.x - route.arrow_dir_x * len, tip.y + len * 0.5f},
                             {},
                             {}});
    head.segments.push_back({path::SegmentKind::close, {}, {}, {}});
    out.push_back(filled(std::move(head), color));
}

} // namespace

std::vector<PathShape> gantt_shapes(const GanttLayout& layout, const GanttStyle& style) {
    std::vector<PathShape> out;
    const float top = layout.rows.empty() ? 0.0f : layout.rows.front().y;
    if (!layout.shading.empty()) {
        path::Path p;
        for (const rhi::Rect& r : layout.shading) {
            append_rounded_rect(p, r, {});
        }
        out.push_back(filled(std::move(p), style.shading));
    }
    if (!layout.grid_x.empty()) {
        path::Path p;
        for (const float x : layout.grid_x) {
            p.segments.push_back({path::SegmentKind::move_to, PointF{x, top}, {}, {}});
            p.segments.push_back(
                {path::SegmentKind::line_to, PointF{x, top + layout.content_height}, {}, {}});
        }
        out.push_back(stroked(std::move(p), style.grid, style.grid_width));
    }
    for (const GanttGroupBar& g : layout.group_bars) {
        path::Path p;
        append_rounded_rect(p, g.rect, clamp_corner_radii(g.rect, {2.0f, 2.0f, 2.0f, 2.0f}));
        out.push_back(filled(std::move(p), style.group));
    }
    for (const GanttBar& bar : layout.bars) {
        if (bar.visible) {
            add_bar(out, bar, style);
        }
    }
    for (const GanttRoute& route : layout.routes) {
        if (route.visible && route.points.size() >= 2) {
            add_route(out, route, style);
        }
    }
    if (layout.today_x) {
        path::Path p;
        p.segments.push_back({path::SegmentKind::move_to, PointF{*layout.today_x, top}, {}, {}});
        p.segments.push_back({path::SegmentKind::line_to,
                              PointF{*layout.today_x, top + layout.content_height},
                              {},
                              {}});
        out.push_back(stroked(std::move(p), style.today, style.today_width));
    }
    return out;
}

std::uint64_t gantt_shapes_hash(const std::vector<PathShape>& shapes) noexcept {
    std::uint64_t h = 1469598103934665603ULL;
    const auto mix = [&h](std::uint64_t v) {
        h ^= v;
        h *= 1099511628211ULL;
    };
    const auto mix_float = [&](float f) { mix(std::bit_cast<std::uint32_t>(f)); };
    const auto mix_color = [&](const Rgba8& c) {
        mix((static_cast<std::uint64_t>(c.r) << 24) | (static_cast<std::uint64_t>(c.g) << 16) |
            (static_cast<std::uint64_t>(c.b) << 8) | c.a);
    };
    for (const PathShape& s : shapes) {
        mix(s.path.segments.size());
        for (const path::PathSegment& seg : s.path.segments) {
            mix(static_cast<std::uint64_t>(seg.kind));
            mix_float(seg.p0.x);
            mix_float(seg.p0.y);
            mix_float(seg.p1.x);
            mix_float(seg.p1.y);
            mix_float(seg.p2.x);
            mix_float(seg.p2.y);
        }
        mix(s.paint.fill ? 1U : 0U);
        if (s.paint.fill) {
            mix_color(*s.paint.fill);
        }
        mix(s.paint.stroke ? 1U : 0U);
        if (s.paint.stroke) {
            mix_color(s.paint.stroke->color);
            mix_float(s.paint.stroke->width);
        }
    }
    return h;
}

} // namespace tessera::ui::chart
