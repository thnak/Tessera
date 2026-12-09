// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_map_projection.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tessera::ui::chart {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180.0;

double rad(double degrees) noexcept {
    return degrees * kDeg;
}

double deg(double radians) noexcept {
    return radians / kDeg;
}

bool finite2(double a, double b) noexcept {
    return std::isfinite(a) && std::isfinite(b);
}

struct Conic {
    double n = 0.0;
    double c = 0.0;
    double rho0 = 0.0;
};

std::optional<Conic> conic(const MapProjectionSpec& s) noexcept {
    const double p1 = rad(std::clamp(s.parallel_1, -90.0, 90.0));
    const double p2 = rad(std::clamp(s.parallel_2, -90.0, 90.0));
    const double n = (std::sin(p1) + std::sin(p2)) / 2.0;
    if (std::fabs(n) < 1e-9) {
        return std::nullopt; // parallels symmetric about the equator: the cone degenerates
    }
    const double c = std::cos(p1) * std::cos(p1) + 2.0 * n * std::sin(p1);
    const double arg = c - 2.0 * n * std::sin(rad(std::clamp(s.center_lat, -90.0, 90.0)));
    if (arg < 0.0) {
        return std::nullopt;
    }
    return Conic{n, c, std::sqrt(arg) / n};
}

} // namespace

double map_wrap_longitude(double lon) noexcept {
    if (!std::isfinite(lon)) {
        return 0.0;
    }
    double w = std::fmod(lon + 180.0, 360.0);
    if (w < 0.0) {
        w += 360.0;
    }
    return w - 180.0;
}

std::optional<MapXY> map_project(const MapProjectionSpec& spec, MapLonLat p) noexcept {
    if (!finite2(p.lon, p.lat)) {
        return std::nullopt;
    }
    const double lat_limit =
        spec.kind == MapProjectionKind::Mercator ? kMapMaxMercatorLatitude : 90.0;
    const double lat = std::clamp(p.lat, -lat_limit, lat_limit);
    const double dl = rad(map_wrap_longitude(p.lon - spec.center_lon));
    const double phi = rad(lat);
    switch (spec.kind) {
    case MapProjectionKind::Mercator:
        return MapXY{dl, -std::log(std::tan(kPi / 4.0 + phi / 2.0))};
    case MapProjectionKind::Equirectangular:
        return MapXY{dl, -phi};
    case MapProjectionKind::EqualArea:
        return MapXY{dl, -std::sin(phi)};
    case MapProjectionKind::Albers: {
        const std::optional<Conic> k = conic(spec);
        if (!k) {
            return std::nullopt;
        }
        const double arg = k->c - 2.0 * k->n * std::sin(phi);
        if (arg < 0.0) {
            return std::nullopt;
        }
        const double rho = std::sqrt(arg) / k->n;
        const double theta = k->n * dl;
        return MapXY{rho * std::sin(theta), -(k->rho0 - rho * std::cos(theta))};
    }
    case MapProjectionKind::Orthographic: {
        const double phi0 = rad(std::clamp(spec.center_lat, -90.0, 90.0));
        const double cos_c =
            std::sin(phi0) * std::sin(phi) + std::cos(phi0) * std::cos(phi) * std::cos(dl);
        if (cos_c < 0.0) {
            return std::nullopt; // the far side of the globe
        }
        const double x = std::cos(phi) * std::sin(dl);
        const double y =
            std::cos(phi0) * std::sin(phi) - std::sin(phi0) * std::cos(phi) * std::cos(dl);
        return MapXY{x, -y};
    }
    }
    return std::nullopt;
}

std::optional<MapLonLat> map_unproject(const MapProjectionSpec& spec, MapXY p) noexcept {
    if (!finite2(p.x, p.y)) {
        return std::nullopt;
    }
    switch (spec.kind) {
    case MapProjectionKind::Mercator: {
        const double lat = deg(2.0 * std::atan(std::exp(-p.y)) - kPi / 2.0);
        return MapLonLat{map_wrap_longitude(deg(p.x) + spec.center_lon), lat};
    }
    case MapProjectionKind::Equirectangular:
        if (std::fabs(p.y) > kPi / 2.0) {
            return std::nullopt;
        }
        return MapLonLat{map_wrap_longitude(deg(p.x) + spec.center_lon), deg(-p.y)};
    case MapProjectionKind::EqualArea:
        if (std::fabs(p.y) > 1.0) {
            return std::nullopt;
        }
        return MapLonLat{map_wrap_longitude(deg(p.x) + spec.center_lon), deg(std::asin(-p.y))};
    case MapProjectionKind::Albers: {
        const std::optional<Conic> k = conic(spec);
        if (!k) {
            return std::nullopt;
        }
        const double yy = k->rho0 + p.y; // planar y is down: rho0 - y_up
        double rho = std::hypot(p.x, yy);
        if (k->n < 0.0) {
            rho = -rho;
        }
        const double theta = k->n < 0.0 ? std::atan2(-p.x, -yy) : std::atan2(p.x, yy);
        const double s = (k->c - rho * rho * k->n * k->n) / (2.0 * k->n);
        if (std::fabs(s) > 1.0) {
            return std::nullopt;
        }
        return MapLonLat{map_wrap_longitude(deg(theta / k->n) + spec.center_lon),
                         deg(std::asin(s))};
    }
    case MapProjectionKind::Orthographic: {
        const double x = p.x;
        const double y = -p.y;
        const double rho = std::hypot(x, y);
        if (rho > 1.0) {
            return std::nullopt;
        }
        const double phi0 = rad(std::clamp(spec.center_lat, -90.0, 90.0));
        if (rho < 1e-12) {
            return MapLonLat{map_wrap_longitude(spec.center_lon), deg(phi0)};
        }
        const double c = std::asin(rho);
        const double lat = std::asin(std::clamp(
            std::cos(c) * std::sin(phi0) + y * std::sin(c) * std::cos(phi0) / rho, -1.0, 1.0));
        const double lon = std::atan2(x * std::sin(c), rho * std::cos(phi0) * std::cos(c) -
                                                           y * std::sin(phi0) * std::sin(c));
        return MapLonLat{map_wrap_longitude(deg(lon) + spec.center_lon), deg(lat)};
    }
    }
    return std::nullopt;
}

MapTransform map_fit(const MapProjectionSpec& spec, std::span<const MapLonLat> points,
                     const rendering::rhi::Rect& area, float padding) noexcept {
    double lo_x = std::numeric_limits<double>::infinity();
    double lo_y = lo_x;
    double hi_x = -lo_x;
    double hi_y = -lo_x;
    for (const MapLonLat& p : points) {
        const std::optional<MapXY> q = map_project(spec, p);
        if (!q) {
            continue;
        }
        lo_x = std::min(lo_x, q->x);
        hi_x = std::max(hi_x, q->x);
        lo_y = std::min(lo_y, q->y);
        hi_y = std::max(hi_y, q->y);
    }
    const double pad = std::max(0.0, static_cast<double>(padding));
    const double w = std::max(0.0, static_cast<double>(area.width) - 2.0 * pad);
    const double h = std::max(0.0, static_cast<double>(area.height) - 2.0 * pad);
    const double cx = static_cast<double>(area.x) + static_cast<double>(area.width) / 2.0;
    const double cy = static_cast<double>(area.y) + static_cast<double>(area.height) / 2.0;
    if (lo_x > hi_x) {
        return {1.0, cx, cy};
    }
    const double sx =
        (hi_x - lo_x) > 0.0 ? w / (hi_x - lo_x) : std::numeric_limits<double>::infinity();
    const double sy =
        (hi_y - lo_y) > 0.0 ? h / (hi_y - lo_y) : std::numeric_limits<double>::infinity();
    double scale = std::min(sx, sy);
    if (!std::isfinite(scale)) {
        scale = 1.0; // a single point: nothing to fit
    }
    return {scale, cx - (lo_x + hi_x) / 2.0 * scale, cy - (lo_y + hi_y) / 2.0 * scale};
}

} // namespace tessera::ui::chart
