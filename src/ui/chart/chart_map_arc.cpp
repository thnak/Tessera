// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_map_arc.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180.0;

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

Vec3 to_vec(MapLonLat p) noexcept {
    const double lon = p.lon * kDeg;
    const double lat = p.lat * kDeg;
    return {std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat)};
}

MapLonLat from_vec(Vec3 v) noexcept {
    return {std::atan2(v.y, v.x) / kDeg, std::atan2(v.z, std::hypot(v.x, v.y)) / kDeg};
}

double clamp_lat(double lat) noexcept {
    return std::clamp(lat, -90.0, 90.0);
}

// Samples of the arc a..b in unwrapped longitude order, longitudes normalised to [-180, 180].
std::vector<MapLonLat> sample_arc(MapLonLat a, MapLonLat b, const MapArcOptions& o) {
    a.lat = clamp_lat(a.lat);
    b.lat = clamp_lat(b.lat);
    a.lon = map_wrap_longitude(a.lon);
    b.lon = map_wrap_longitude(b.lon);
    const double step = std::clamp(o.max_step_deg, 0.05, 30.0);
    double dlon = b.lon - a.lon;
    if (dlon > 180.0) {
        dlon -= 360.0; // the short way round
    } else if (dlon < -180.0) {
        dlon += 360.0;
    }
    const double omega = map_angular_distance_deg(a, b);
    const bool straight = o.straight || omega < 1e-9 || omega > 180.0 - 1e-6;
    const double extent = straight ? std::max(std::fabs(dlon), std::fabs(b.lat - a.lat)) : omega;
    const std::size_t cap = std::max<std::size_t>(o.max_points, 2);
    const std::size_t segments = std::clamp<std::size_t>(
        static_cast<std::size_t>(std::ceil(extent / step - 1e-9)), 1, cap - 1);
    std::vector<MapLonLat> out;
    out.reserve(segments + 1);
    const Vec3 va = to_vec(a);
    const Vec3 vb = to_vec(b);
    const double sin_omega = std::sin(omega * kDeg);
    for (std::size_t i = 0; i <= segments; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(segments);
        if (i == 0) {
            out.push_back(a);
        } else if (i == segments) {
            out.push_back(b);
        } else if (straight) {
            out.push_back({map_wrap_longitude(a.lon + dlon * t), a.lat + (b.lat - a.lat) * t});
        } else {
            const double wa = std::sin((1.0 - t) * omega * kDeg) / sin_omega;
            const double wb = std::sin(t * omega * kDeg) / sin_omega;
            out.push_back(
                from_vec({wa * va.x + wb * vb.x, wa * va.y + wb * vb.y, wa * va.z + wb * vb.z}));
        }
    }
    return out;
}

MapPolylineSet cut_antimeridian(const std::vector<MapLonLat>& line) {
    MapPolylineSet out;
    if (line.size() < 2) {
        return out;
    }
    std::vector<MapLonLat> piece{line.front()};
    for (std::size_t i = 1; i < line.size(); ++i) {
        const MapLonLat prev = line[i - 1];
        const MapLonLat cur = line[i];
        const double jump = cur.lon - prev.lon;
        if (std::fabs(jump) > 180.0) {
            // Unwrap the current longitude onto the previous one's side and find the crossing.
            const double edge = prev.lon > 0.0 ? 180.0 : -180.0;
            const double cur_unwrapped = cur.lon + (prev.lon > 0.0 ? 360.0 : -360.0);
            const double span = cur_unwrapped - prev.lon;
            const double t = span != 0.0 ? (edge - prev.lon) / span : 0.0;
            const double lat = prev.lat + (cur.lat - prev.lat) * t;
            if (!(piece.back() == MapLonLat{edge, lat})) {
                piece.push_back({edge, lat});
            }
            if (piece.size() >= 2) {
                out.push_back(std::move(piece));
            }
            piece.assign(1, MapLonLat{-edge, lat});
            // A sample exactly on the meridian is already the new piece's start.
            if (piece.back() == cur) {
                continue;
            }
        }
        piece.push_back(cur);
    }
    if (piece.size() >= 2) {
        out.push_back(std::move(piece));
    }
    return out;
}

} // namespace

double map_angular_distance_deg(MapLonLat a, MapLonLat b) noexcept {
    const Vec3 va = to_vec(a);
    const Vec3 vb = to_vec(b);
    // atan2 of |cross| and dot stays accurate for near-identical and near-antipodal points.
    const Vec3 c{va.y * vb.z - va.z * vb.y, va.z * vb.x - va.x * vb.z, va.x * vb.y - va.y * vb.x};
    const double dot = va.x * vb.x + va.y * vb.y + va.z * vb.z;
    return std::atan2(std::sqrt(c.x * c.x + c.y * c.y + c.z * c.z), dot) / kDeg;
}

MapPolylineSet map_arc(MapLonLat a, MapLonLat b, const MapArcOptions& options) {
    if (!std::isfinite(a.lon) || !std::isfinite(a.lat) || !std::isfinite(b.lon) ||
        !std::isfinite(b.lat)) {
        return {};
    }
    return cut_antimeridian(sample_arc(a, b, options));
}

MapPolylineSet map_route(std::span<const MapLonLat> vertices, const MapArcOptions& options) {
    std::vector<MapLonLat> joined;
    for (std::size_t i = 0; i + 1 < vertices.size(); ++i) {
        const MapLonLat a = vertices[i];
        const MapLonLat b = vertices[i + 1];
        if (!std::isfinite(a.lon) || !std::isfinite(a.lat) || !std::isfinite(b.lon) ||
            !std::isfinite(b.lat)) {
            return {};
        }
        std::vector<MapLonLat> leg = sample_arc(a, b, options);
        const std::size_t from = joined.empty() ? 0 : 1; // the shared vertex once
        joined.insert(joined.end(), leg.begin() + static_cast<std::ptrdiff_t>(from), leg.end());
    }
    return cut_antimeridian(joined);
}

std::vector<std::vector<path::PointF>> map_project_polylines(const MapProjectionSpec& spec,
                                                             const MapTransform& transform,
                                                             const MapPolylineSet& pieces) {
    std::vector<std::vector<path::PointF>> out;
    for (const std::vector<MapLonLat>& piece : pieces) {
        std::vector<path::PointF> run;
        for (const MapLonLat& p : piece) {
            const std::optional<MapXY> q = map_project(spec, p);
            if (q) {
                run.push_back(transform.apply(*q));
                continue;
            }
            if (run.size() >= 2) {
                out.push_back(std::move(run));
            }
            run.clear();
        }
        if (run.size() >= 2) {
            out.push_back(std::move(run));
        }
    }
    return out;
}

double map_polyline_length(std::span<const path::PointF> line) noexcept {
    double sum = 0.0;
    for (std::size_t i = 1; i < line.size(); ++i) {
        sum += std::hypot(static_cast<double>(line[i].x - line[i - 1].x),
                          static_cast<double>(line[i].y - line[i - 1].y));
    }
    return sum;
}

path::PointF map_polyline_point_at(std::span<const path::PointF> line, double distance) noexcept {
    if (line.empty()) {
        return {};
    }
    double left = std::max(0.0, distance);
    for (std::size_t i = 1; i < line.size(); ++i) {
        const double seg = std::hypot(static_cast<double>(line[i].x - line[i - 1].x),
                                      static_cast<double>(line[i].y - line[i - 1].y));
        if (left <= seg && seg > 0.0) {
            const double t = left / seg;
            return {static_cast<float>(line[i - 1].x + (line[i].x - line[i - 1].x) * t),
                    static_cast<float>(line[i - 1].y + (line[i].y - line[i - 1].y) * t)};
        }
        left -= seg;
    }
    return line.back();
}

std::vector<path::PointF> map_flow_beads(std::span<const path::PointF> line, std::size_t count,
                                         double phase, bool reduced_motion) {
    std::vector<path::PointF> out;
    const double length = map_polyline_length(line);
    if (count == 0 || line.size() < 2 || length <= 0.0) {
        return out;
    }
    double shift = reduced_motion || !std::isfinite(phase) ? 0.0 : phase - std::floor(phase);
    out.reserve(count);
    const double spacing = length / static_cast<double>(count);
    for (std::size_t i = 0; i < count; ++i) {
        // Rest positions are the centres of the equal slots, so a bead never sits on an endpoint.
        const double d = (static_cast<double>(i) + 0.5 + shift) * spacing;
        out.push_back(map_polyline_point_at(line, std::fmod(d, length)));
    }
    return out;
}

} // namespace tessera::ui::chart
