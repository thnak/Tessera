// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_raster.hpp"

namespace tessera::ui::chart {

void build_polyline(std::span<const DecimatedPoint> points, double x_shift, const ChartYMap& map,
                    path::Path& out) {
    out.segments.clear();
    for (std::size_t i = 0; i < points.size(); ++i) {
        const path::PointF at{static_cast<float>(points[i].x - x_shift), map.y(points[i].value)};
        out.segments.push_back(
            {i == 0 ? path::SegmentKind::move_to : path::SegmentKind::line_to, at, {}, {}});
        if (points.size() == 1) {
            out.segments.push_back({path::SegmentKind::line_to, at, {}, {}});
        }
    }
}

void build_area_polygon(std::span<const DecimatedPoint> points, double x_shift,
                        const ChartYMap& map, float baseline, path::Path& out) {
    out.segments.clear();
    if (points.size() < 2) {
        return;
    }
    for (std::size_t i = 0; i < points.size(); ++i) {
        const path::PointF at{static_cast<float>(points[i].x - x_shift), map.y(points[i].value)};
        out.segments.push_back(
            {i == 0 ? path::SegmentKind::move_to : path::SegmentKind::line_to, at, {}, {}});
    }
    const auto first_x = static_cast<float>(points.front().x - x_shift);
    const auto last_x = static_cast<float>(points.back().x - x_shift);
    out.segments.push_back({path::SegmentKind::line_to, {last_x, baseline}, {}, {}});
    out.segments.push_back({path::SegmentKind::line_to, {first_x, baseline}, {}, {}});
    out.segments.push_back({path::SegmentKind::close, {}, {}, {}});
}

ChartRasterQuads make_chart_raster_quads(std::uint32_t width, std::uint32_t wrap) noexcept {
    ChartRasterQuads result;
    if (width == 0) {
        return result;
    }
    wrap %= width;
    const auto w = static_cast<float>(width);
    const auto split = static_cast<float>(wrap);
    result.quads[result.count++] = ChartRasterQuad{0.0f, w - split, split / w, 1.0f};
    if (wrap != 0) {
        result.quads[result.count++] = ChartRasterQuad{w - split, split, 0.0f, split / w};
    }
    return result;
}

} // namespace tessera::ui::chart
