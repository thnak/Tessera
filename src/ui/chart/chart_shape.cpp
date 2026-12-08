// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_shape.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace tessera::ui::chart {
namespace {

using path::PathSegment;
using path::PointF;
using path::SegmentKind;
using rendering::rhi::Rect;

constexpr float kCircleKappa = 0.5522847498f;
constexpr float kHalfSqrt3 = 0.8660254038f;

constexpr std::array<std::pair<ChartMarkerShape, std::string_view>, 5> kMarkerNames{{
    {ChartMarkerShape::Circle, "circle"},
    {ChartMarkerShape::Square, "square"},
    {ChartMarkerShape::Diamond, "diamond"},
    {ChartMarkerShape::Triangle, "triangle"},
    {ChartMarkerShape::Cross, "cross"},
}};

void polygon(path::Path& p, std::initializer_list<PointF> points) {
    bool first = true;
    for (const PointF& pt : points) {
        p.segments.push_back({first ? SegmentKind::move_to : SegmentKind::line_to, pt, {}, {}});
        first = false;
    }
    p.segments.push_back({SegmentKind::close, {}, {}, {}});
}

void rect_outline(path::Path& p, const Rect& r) {
    const float x1 = r.x + r.width;
    const float y1 = r.y + r.height;
    polygon(p, {{r.x, r.y}, {x1, r.y}, {x1, y1}, {r.x, y1}});
}

} // namespace

std::string_view chart_marker_name(ChartMarkerShape shape) noexcept {
    for (const auto& [value, name] : kMarkerNames) {
        if (value == shape) {
            return name;
        }
    }
    return "circle";
}

std::optional<ChartMarkerShape> chart_marker_from_name(std::string_view name) noexcept {
    for (const auto& [value, text] : kMarkerNames) {
        if (text == name) {
            return value;
        }
    }
    return std::nullopt;
}

void append_marker(path::Path& p, ChartMarkerShape shape, PointF c, float size) {
    if (!std::isfinite(size) || !(size > 0.0f)) {
        return;
    }
    switch (shape) {
    case ChartMarkerShape::Circle: {
        const float k = size * kCircleKappa;
        p.segments.push_back({SegmentKind::move_to, {c.x + size, c.y}, {}, {}});
        p.segments.push_back({SegmentKind::cubic_to,
                              {c.x + size, c.y + k},
                              {c.x + k, c.y + size},
                              {c.x, c.y + size}});
        p.segments.push_back({SegmentKind::cubic_to,
                              {c.x - k, c.y + size},
                              {c.x - size, c.y + k},
                              {c.x - size, c.y}});
        p.segments.push_back({SegmentKind::cubic_to,
                              {c.x - size, c.y - k},
                              {c.x - k, c.y - size},
                              {c.x, c.y - size}});
        p.segments.push_back({SegmentKind::cubic_to,
                              {c.x + k, c.y - size},
                              {c.x + size, c.y - k},
                              {c.x + size, c.y}});
        p.segments.push_back({SegmentKind::close, {}, {}, {}});
        return;
    }
    case ChartMarkerShape::Square:
        rect_outline(p, {c.x - size, c.y - size, 2.0f * size, 2.0f * size});
        return;
    case ChartMarkerShape::Diamond:
        polygon(p, {{c.x, c.y - size}, {c.x + size, c.y}, {c.x, c.y + size}, {c.x - size, c.y}});
        return;
    case ChartMarkerShape::Triangle:
        polygon(p, {{c.x, c.y - size},
                    {c.x + kHalfSqrt3 * size, c.y + 0.5f * size},
                    {c.x - kHalfSqrt3 * size, c.y + 0.5f * size}});
        return;
    case ChartMarkerShape::Cross: {
        const float a = size / 3.0f; // arm half-width
        polygon(p, {{c.x - a, c.y - size},
                    {c.x + a, c.y - size},
                    {c.x + a, c.y - a},
                    {c.x + size, c.y - a},
                    {c.x + size, c.y + a},
                    {c.x + a, c.y + a},
                    {c.x + a, c.y + size},
                    {c.x - a, c.y + size},
                    {c.x - a, c.y + a},
                    {c.x - size, c.y + a},
                    {c.x - size, c.y - a},
                    {c.x - a, c.y - a}});
        return;
    }
    }
}

ChartCornerRadii clamp_corner_radii(const Rect& r, ChartCornerRadii c) noexcept {
    auto fix = [](float v) { return std::isfinite(v) && v > 0.0f ? v : 0.0f; };
    c = {fix(c.top_left), fix(c.top_right), fix(c.bottom_right), fix(c.bottom_left)};
    float scale = 1.0f;
    auto fit = [&](float side, float sum) {
        if (sum > side && sum > 0.0f) {
            scale = std::min(scale, side / sum);
        }
    };
    fit(r.width, c.top_left + c.top_right);
    fit(r.width, c.bottom_left + c.bottom_right);
    fit(r.height, c.top_left + c.bottom_left);
    fit(r.height, c.top_right + c.bottom_right);
    if (scale < 1.0f) {
        c.top_left *= scale;
        c.top_right *= scale;
        c.bottom_right *= scale;
        c.bottom_left *= scale;
    }
    return c;
}

ChartCornerRadii bar_corner_radii(const Rect& rect, bool horizontal, bool positive_end,
                                  float radius, ChartBarRadiusApplication application,
                                  bool rounded) noexcept {
    if (!rounded || !std::isfinite(radius) || !(radius > 0.0f)) {
        return {};
    }
    ChartCornerRadii r;
    if (application == ChartBarRadiusApplication::Around) {
        r = {radius, radius, radius, radius};
    } else if (!horizontal) {
        if (positive_end) {
            r.top_left = r.top_right = radius;
        } else {
            r.bottom_left = r.bottom_right = radius;
        }
    } else if (positive_end) {
        r.top_right = r.bottom_right = radius;
    } else {
        r.top_left = r.bottom_left = radius;
    }
    return clamp_corner_radii(rect, r);
}

void append_rounded_rect(path::Path& p, const Rect& rect, ChartCornerRadii radii) {
    radii = clamp_corner_radii(rect, radii);
    if (!radii.any()) {
        rect_outline(p, rect);
        return;
    }
    const float x0 = rect.x;
    const float y0 = rect.y;
    const float x1 = rect.x + rect.width;
    const float y1 = rect.y + rect.height;
    const float k = 1.0f - kCircleKappa;
    p.segments.push_back({SegmentKind::move_to, {x0 + radii.top_left, y0}, {}, {}});
    p.segments.push_back({SegmentKind::line_to, {x1 - radii.top_right, y0}, {}, {}});
    if (radii.top_right > 0.0f) {
        const float r = radii.top_right;
        p.segments.push_back(
            {SegmentKind::cubic_to, {x1 - r * k, y0}, {x1, y0 + r * k}, {x1, y0 + r}});
    }
    p.segments.push_back({SegmentKind::line_to, {x1, y1 - radii.bottom_right}, {}, {}});
    if (radii.bottom_right > 0.0f) {
        const float r = radii.bottom_right;
        p.segments.push_back(
            {SegmentKind::cubic_to, {x1, y1 - r * k}, {x1 - r * k, y1}, {x1 - r, y1}});
    }
    p.segments.push_back({SegmentKind::line_to, {x0 + radii.bottom_left, y1}, {}, {}});
    if (radii.bottom_left > 0.0f) {
        const float r = radii.bottom_left;
        p.segments.push_back(
            {SegmentKind::cubic_to, {x0 + r * k, y1}, {x0, y1 - r * k}, {x0, y1 - r}});
    }
    p.segments.push_back({SegmentKind::line_to, {x0, y0 + radii.top_left}, {}, {}});
    if (radii.top_left > 0.0f) {
        const float r = radii.top_left;
        p.segments.push_back(
            {SegmentKind::cubic_to, {x0, y0 + r * k}, {x0 + r * k, y0}, {x0 + r, y0}});
    }
    p.segments.push_back({SegmentKind::close, {}, {}, {}});
}

std::vector<PointF> rounded_rect_polygon(const Rect& rect, ChartCornerRadii radii, int steps) {
    radii = clamp_corner_radii(rect, radii);
    steps = std::clamp(steps, 1, 32);
    std::vector<PointF> out;
    const float x0 = rect.x;
    const float y0 = rect.y;
    const float x1 = rect.x + rect.width;
    const float y1 = rect.y + rect.height;
    constexpr float kHalfPi = 1.57079632679489661923f;
    // One corner: the arc from angle a0 to a0 + 90 degrees around (cx, cy); radius 0 is a point.
    auto corner = [&](float cx, float cy, float r, float a0, PointF sharp) {
        if (!(r > 0.0f)) {
            out.push_back(sharp);
            return;
        }
        for (int i = 0; i <= steps; ++i) {
            const float a = a0 + kHalfPi * static_cast<float>(i) / static_cast<float>(steps);
            out.push_back({cx + r * std::cos(a), cy + r * std::sin(a)});
        }
    };
    corner(x0 + radii.top_left, y0 + radii.top_left, radii.top_left, 2.0f * kHalfPi, {x0, y0});
    corner(x1 - radii.top_right, y0 + radii.top_right, radii.top_right, -kHalfPi, {x1, y0});
    corner(x1 - radii.bottom_right, y1 - radii.bottom_right, radii.bottom_right, 0.0f, {x1, y1});
    corner(x0 + radii.bottom_left, y1 - radii.bottom_left, radii.bottom_left, kHalfPi, {x0, y1});
    return out;
}

} // namespace tessera::ui::chart
