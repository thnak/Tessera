// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_curve.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace tessera::ui::chart {
namespace {

using path::PathSegment;
using path::PointF;
using path::SegmentKind;

bool finite_point(PointF p) noexcept {
    return std::isfinite(p.x) && std::isfinite(p.y);
}

// Maximal runs of finite points, as [begin, end) index pairs.
std::vector<std::pair<std::size_t, std::size_t>> runs_of(std::span<const PointF> points) {
    std::vector<std::pair<std::size_t, std::size_t>> runs;
    std::size_t i = 0;
    while (i < points.size()) {
        if (!finite_point(points[i])) {
            ++i;
            continue;
        }
        std::size_t j = i;
        while (j < points.size() && finite_point(points[j])) {
            ++j;
        }
        runs.emplace_back(i, j);
        i = j;
    }
    return runs;
}

PathSegment move(PointF p) {
    return {SegmentKind::move_to, p, {}, {}};
}
PathSegment line(PointF p) {
    return {SegmentKind::line_to, p, {}, {}};
}
PathSegment cubic(PointF c1, PointF c2, PointF to) {
    return {SegmentKind::cubic_to, c1, c2, to};
}

// Fritsch-Carlson tangents for a run with strictly increasing x; empty when x is not increasing.
std::vector<float> monotone_tangents(std::span<const PointF> run) {
    const std::size_t n = run.size();
    std::vector<float> slope(n - 1);
    for (std::size_t k = 0; k + 1 < n; ++k) {
        const float dx = run[k + 1].x - run[k].x;
        if (!(dx > 0.0f)) {
            return {};
        }
        slope[k] = (run[k + 1].y - run[k].y) / dx;
    }
    std::vector<float> m(n);
    m[0] = slope[0];
    m[n - 1] = slope[n - 2];
    for (std::size_t k = 1; k + 1 < n; ++k) {
        m[k] = slope[k - 1] * slope[k] <= 0.0f ? 0.0f : 0.5f * (slope[k - 1] + slope[k]);
    }
    for (std::size_t k = 0; k + 1 < n; ++k) {
        if (slope[k] == 0.0f) {
            m[k] = 0.0f;
            m[k + 1] = 0.0f;
            continue;
        }
        const float a = m[k] / slope[k];
        const float b = m[k + 1] / slope[k];
        const float s = a * a + b * b;
        if (s > 9.0f) {
            const float tau = 3.0f / std::sqrt(s);
            m[k] = tau * a * slope[k];
            m[k + 1] = tau * b * slope[k];
        }
    }
    return m;
}

// The segments after the move_to of one run.
void run_segments(std::span<const PointF> run, ChartCurve curve, std::vector<PathSegment>& out) {
    const std::size_t n = run.size();
    if (curve == ChartCurve::Smooth && n > 2) {
        for (std::size_t k = 0; k + 1 < n; ++k) {
            const PointF p0 = run[k == 0 ? 0 : k - 1];
            const PointF p1 = run[k];
            const PointF p2 = run[k + 1];
            const PointF p3 = run[k + 2 < n ? k + 2 : n - 1];
            out.push_back(cubic({p1.x + (p2.x - p0.x) / 6.0f, p1.y + (p2.y - p0.y) / 6.0f},
                                {p2.x - (p3.x - p1.x) / 6.0f, p2.y - (p3.y - p1.y) / 6.0f}, p2));
        }
        return;
    }
    if (curve == ChartCurve::Monotone && n > 2) {
        const std::vector<float> m = monotone_tangents(run);
        if (!m.empty()) {
            for (std::size_t k = 0; k + 1 < n; ++k) {
                const float third = (run[k + 1].x - run[k].x) / 3.0f;
                out.push_back(cubic({run[k].x + third, run[k].y + m[k] * third},
                                    {run[k + 1].x - third, run[k + 1].y - m[k + 1] * third},
                                    run[k + 1]));
            }
            return;
        }
    }
    for (std::size_t k = 1; k < n; ++k) {
        if (curve == ChartCurve::Stepline) {
            out.push_back(line({run[k].x, run[k - 1].y}));
        }
        out.push_back(line(run[k]));
    }
}

PointF at(const PathSegment& s) {
    switch (s.kind) {
    case SegmentKind::quad_to:
        return s.p1;
    case SegmentKind::cubic_to:
        return s.p2;
    default:
        return s.p0;
    }
}

} // namespace

std::string_view chart_curve_name(ChartCurve curve) noexcept {
    switch (curve) {
    case ChartCurve::Smooth:
        return "smooth";
    case ChartCurve::Monotone:
        return "monotone";
    case ChartCurve::Stepline:
        return "stepline";
    case ChartCurve::Straight:
        break;
    }
    return "straight";
}

std::vector<PathSegment> build_curve_path(std::span<const PointF> points, ChartCurve curve) {
    std::vector<PathSegment> out;
    for (const auto& [begin, end] : runs_of(points)) {
        if (end - begin < 2) {
            continue;
        }
        const std::span<const PointF> run = points.subspan(begin, end - begin);
        out.push_back(move(run.front()));
        run_segments(run, curve, out);
    }
    return out;
}

std::vector<PathSegment> build_area_path(std::span<const PointF> points, ChartCurve curve,
                                         float baseline_y) {
    std::vector<PathSegment> out;
    for (const auto& [begin, end] : runs_of(points)) {
        if (end - begin < 2) {
            continue;
        }
        const std::span<const PointF> run = points.subspan(begin, end - begin);
        out.push_back(move(run.front()));
        run_segments(run, curve, out);
        out.push_back(line({run.back().x, baseline_y}));
        out.push_back(line({run.front().x, baseline_y}));
        out.push_back({SegmentKind::close, {}, {}, {}});
    }
    return out;
}

std::vector<std::vector<PointF>> flatten_segments(std::span<const PathSegment> segments,
                                                  int steps) {
    steps = std::clamp(steps, 1, 64);
    std::vector<std::vector<PointF>> out;
    PointF current;
    PointF start;
    for (const PathSegment& s : segments) {
        switch (s.kind) {
        case SegmentKind::move_to:
            out.push_back({s.p0});
            current = start = s.p0;
            break;
        case SegmentKind::line_to:
            if (!out.empty()) {
                out.back().push_back(s.p0);
            }
            current = s.p0;
            break;
        case SegmentKind::quad_to:
        case SegmentKind::cubic_to: {
            if (out.empty()) {
                break;
            }
            const bool quad = s.kind == SegmentKind::quad_to;
            for (int i = 1; i <= steps; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(steps);
                const float u = 1.0f - t;
                PointF p;
                if (quad) {
                    p = {u * u * current.x + 2.0f * u * t * s.p0.x + t * t * s.p1.x,
                         u * u * current.y + 2.0f * u * t * s.p0.y + t * t * s.p1.y};
                } else {
                    const float a = u * u * u;
                    const float b = 3.0f * u * u * t;
                    const float c = 3.0f * u * t * t;
                    const float d = t * t * t;
                    p = {a * current.x + b * s.p0.x + c * s.p1.x + d * s.p2.x,
                         a * current.y + b * s.p0.y + c * s.p1.y + d * s.p2.y};
                }
                out.back().push_back(p);
            }
            current = at(s);
            break;
        }
        case SegmentKind::close:
            if (!out.empty()) {
                out.back().push_back(start);
            }
            current = start;
            break;
        }
    }
    return out;
}

bool chart_dash_array_valid(std::span<const float> dash_array) noexcept {
    if (dash_array.size() > path::kGpuMaxDashEntries) {
        return false;
    }
    return std::ranges::all_of(dash_array, [](float v) { return std::isfinite(v) && v >= 0.0f; });
}

std::vector<float> chart_dash_pattern(std::span<const float> dash_array) {
    const bool bad =
        std::ranges::any_of(dash_array, [](float v) { return !std::isfinite(v) || v < 0.0f; });
    if (bad || dash_array.empty()) {
        return {};
    }
    return path::normalized_dash_pattern({dash_array.begin(), dash_array.end()});
}

std::vector<ChartDashSpan> dash_spans(float length, std::span<const float> pattern, float offset) {
    std::vector<ChartDashSpan> out;
    if (!(length > 0.0f)) {
        return out;
    }
    float period = 0.0f;
    for (const float v : pattern) {
        period += v;
    }
    if (pattern.size() < 2 || pattern.size() % 2 != 0 || !(period > 0.0f)) {
        out.push_back({0.0f, length});
        return out;
    }
    // Position inside the pattern at distance 0.
    float phase = std::fmod(offset, period);
    if (phase < 0.0f) {
        phase += period;
    }
    std::size_t index = 0;
    while (phase >= pattern[index]) {
        phase -= pattern[index];
        index = (index + 1) % pattern.size();
    }
    float pos = 0.0f;
    float remaining = pattern[index] - phase;
    // A pattern of zero "on" entries or a tiny period would otherwise loop for ever or for ages.
    std::size_t steps = 0;
    while (pos < length && out.size() < kMaxChartDashSpans && steps++ < 4 * kMaxChartDashSpans) {
        const float end = std::min(length, pos + remaining);
        if (index % 2 == 0 && end > pos) {
            out.push_back({pos, end});
        }
        pos = end;
        index = (index + 1) % pattern.size();
        remaining = pattern[index];
    }
    return out;
}

std::vector<std::vector<PointF>> dash_polyline(std::span<const PointF> polyline,
                                               std::span<const float> pattern, float offset) {
    std::vector<std::vector<PointF>> out;
    if (polyline.size() < 2) {
        return out;
    }
    std::vector<float> cumulative(polyline.size(), 0.0f);
    for (std::size_t i = 1; i < polyline.size(); ++i) {
        cumulative[i] = cumulative[i - 1] + std::hypot(polyline[i].x - polyline[i - 1].x,
                                                       polyline[i].y - polyline[i - 1].y);
    }
    auto point_at = [&](float d, std::size_t& seg) {
        while (seg + 2 < polyline.size() && cumulative[seg + 1] < d) {
            ++seg;
        }
        const float span = cumulative[seg + 1] - cumulative[seg];
        const float t = span > 0.0f ? std::clamp((d - cumulative[seg]) / span, 0.0f, 1.0f) : 0.0f;
        return PointF{polyline[seg].x + (polyline[seg + 1].x - polyline[seg].x) * t,
                      polyline[seg].y + (polyline[seg + 1].y - polyline[seg].y) * t};
    };
    for (const ChartDashSpan& span : dash_spans(cumulative.back(), pattern, offset)) {
        std::size_t seg = 0;
        std::vector<PointF> piece{point_at(span.from, seg)};
        for (std::size_t i = 1; i + 1 < polyline.size(); ++i) {
            if (cumulative[i] > span.from && cumulative[i] < span.to) {
                piece.push_back(polyline[i]);
            }
        }
        std::size_t end_seg = 0;
        piece.push_back(point_at(span.to, end_seg));
        out.push_back(std::move(piece));
    }
    return out;
}

path::GpuPathShape chart_gpu_stroke(std::span<const PointF> polyline, float width,
                                    path::Rgba8 color, std::span<const float> dash_array) {
    path::GpuPathShape shape;
    shape.rgba = path::pack_rgba(color);
    shape.half_width = width * 0.5f;
    shape.open = true;
    shape.dash = chart_dash_pattern(dash_array);
    for (std::size_t i = 1; i < polyline.size(); ++i) {
        shape.contours.insert(shape.contours.end(),
                              {polyline[i - 1].x, polyline[i - 1].y, polyline[i].x, polyline[i].y});
    }
    return shape;
}

} // namespace tessera::ui::chart
