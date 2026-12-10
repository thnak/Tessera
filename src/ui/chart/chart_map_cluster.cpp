// SPDX-License-Identifier: MIT
//
// Point clustering and hexbin aggregation (chart_map_cluster.hpp).

#include "tessera/ui/chart/chart_map_cluster.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <utility>

namespace tessera::ui::chart {

namespace {

using rendering::path::PointF;

constexpr double kSqrt3 = 1.7320508075688772;

float cell_px(const MapClusterOptions& o, float scale) noexcept {
    const float zoom = std::max(1.0f, std::isfinite(o.zoom) ? o.zoom : 1.0f);
    const float cell = std::isfinite(o.cell) && o.cell > 1.0f ? o.cell : 1.0f;
    return std::max(1.0f, cell * (scale > 0.0f ? scale : 1.0f) / zoom);
}

// Pointy-top hexagons of circumradius `size`: pixel to axial cell by cube rounding.
std::pair<std::int32_t, std::int32_t> hex_cell(PointF p, double size) noexcept {
    const double q = (kSqrt3 / 3.0 * p.x - p.y / 3.0) / size;
    const double r = (2.0 / 3.0 * p.y) / size;
    double x = q;
    double z = r;
    double y = -x - z;
    double rx = std::round(x);
    double ry = std::round(y);
    double rz = std::round(z);
    const double dx = std::fabs(rx - x);
    const double dy = std::fabs(ry - y);
    const double dz = std::fabs(rz - z);
    if (dx > dy && dx > dz) {
        rx = -ry - rz;
    } else if (dy > dz) {
        ry = -rx - rz;
    } else {
        rz = -rx - ry;
    }
    return {static_cast<std::int32_t>(rx), static_cast<std::int32_t>(rz)};
}

} // namespace

std::string_view map_cluster_shape_name(MapClusterShape shape) noexcept {
    return shape == MapClusterShape::Hex ? "hex" : "grid";
}

bool map_cluster_shape_from_name(std::string_view name, MapClusterShape& out) noexcept {
    if (name == "grid") {
        out = MapClusterShape::Grid;
        return true;
    }
    if (name == "hex") {
        out = MapClusterShape::Hex;
        return true;
    }
    return false;
}

std::vector<MapCluster> map_cluster_points(std::span<const MapClusterPoint> points,
                                           const MapClusterOptions& options, float scale) {
    const float cell = cell_px(options, scale);
    // Ordered by (row, col) so the output never depends on hash order.
    std::map<std::pair<std::int32_t, std::int32_t>, std::vector<std::size_t>> bins;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const PointF p = points[i].at;
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) {
            continue;
        }
        std::int32_t col = 0;
        std::int32_t row = 0;
        if (options.shape == MapClusterShape::Hex) {
            std::tie(col, row) = hex_cell(p, cell / kSqrt3);
        } else {
            col = static_cast<std::int32_t>(std::floor(p.x / cell));
            row = static_cast<std::int32_t>(std::floor(p.y / cell));
        }
        bins[{row, col}].push_back(i);
    }
    const auto make = [&](std::int32_t col, std::int32_t row,
                          std::span<const std::size_t> members) {
        MapCluster c;
        c.col = col;
        c.row = row;
        double sx = 0.0;
        double sy = 0.0;
        for (const std::size_t m : members) {
            sx += points[m].at.x;
            sy += points[m].at.y;
            c.sum += points[m].value;
            c.members.push_back(m);
        }
        const double n = static_cast<double>(members.size());
        c.center = {static_cast<float>(sx / n), static_cast<float>(sy / n)};
        return c;
    };
    std::vector<MapCluster> out;
    const std::size_t min_points = std::max<std::size_t>(1, options.min_points);
    for (const auto& [key, members] : bins) {
        if (members.size() >= min_points) {
            out.push_back(make(key.second, key.first, members));
        } else {
            for (const std::size_t m : members) {
                out.push_back(make(key.second, key.first, std::span<const std::size_t>(&m, 1)));
            }
        }
    }
    return out;
}

std::vector<PointF> map_cluster_cell_polygon(const MapCluster& cluster,
                                             const MapClusterOptions& options, float scale) {
    const float cell = cell_px(options, scale);
    std::vector<PointF> out;
    if (options.shape == MapClusterShape::Hex) {
        const double size = cell / kSqrt3;
        const double cx = size * kSqrt3 * (cluster.col + cluster.row / 2.0);
        const double cy = size * 1.5 * cluster.row;
        for (int i = 0; i < 6; ++i) {
            const double a = 3.14159265358979323846 / 180.0 * (60.0 * i - 90.0);
            out.push_back({static_cast<float>(cx + size * std::cos(a)),
                           static_cast<float>(cy + size * std::sin(a))});
        }
        return out;
    }
    const float x = static_cast<float>(cluster.col) * cell;
    const float y = static_cast<float>(cluster.row) * cell;
    return {{x, y}, {x + cell, y}, {x + cell, y + cell}, {x, y + cell}};
}

} // namespace tessera::ui::chart
