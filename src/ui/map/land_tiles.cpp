// SPDX-License-Identifier: MIT

#include "tessera/ui/map/land_tiles.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <utility>

namespace tessera::ui::map {
namespace {

// A ring in the unit Web-Mercator square (x east, y south) with its vertical extent.
struct Projected {
    std::vector<std::pair<double, double>> points;
    double min_x = 0.0;
    double max_x = 0.0;
    double min_y = 1.0;
    double max_y = 0.0;
};

double mercator_y(double latitude) {
    const double lat =
        std::clamp(latitude, -85.0511287798066, 85.0511287798066) * std::numbers::pi / 180.0;
    return 0.5 - std::log(std::tan(std::numbers::pi / 4.0 + lat / 2.0)) / (2.0 * std::numbers::pi);
}

// Projects one ring with its longitudes unwrapped, so an edge across the antimeridian stays short.
// A ring that goes all the way round (Antarctica) is closed along the nearer pole.
Projected project_ring(const LandRing& ring) {
    Projected p;
    p.points.reserve(ring.size() + 2);
    double lng = 0.0;
    double latitude_sum = 0.0;
    for (const LatLng& at : ring) {
        if (!std::isfinite(at.lat) || !std::isfinite(at.lng)) {
            continue;
        }
        lng = p.points.empty() ? at.lng : lng + std::remainder(at.lng - lng, 360.0);
        latitude_sum += at.lat;
        p.points.emplace_back((lng + 180.0) / 360.0, mercator_y(at.lat));
    }
    if (p.points.size() >= 3 && std::fabs(p.points.back().first - p.points.front().first) > 0.5) {
        const double pole = latitude_sum < 0.0 ? 1.0 : 0.0;
        p.points.emplace_back(p.points.back().first, pole);
        p.points.emplace_back(p.points.front().first, pole);
    }
    if (p.points.empty()) {
        return p;
    }
    p.min_x = p.max_x = p.points.front().first;
    for (const auto& [x, y] : p.points) {
        p.min_x = std::min(p.min_x, x);
        p.max_x = std::max(p.max_x, x);
        p.min_y = std::min(p.min_y, y);
        p.max_y = std::max(p.max_y, y);
    }
    return p;
}

// Every ring, plus a copy one world over for a ring that sticks out of the square.
std::vector<Projected> project(const std::vector<LandRing>& rings) {
    std::vector<Projected> out;
    out.reserve(rings.size());
    for (const LandRing& ring : rings) {
        Projected p = project_ring(ring);
        if (p.points.size() < 3) {
            continue;
        }
        for (const double shift : {-1.0, 1.0}) {
            if (p.max_x + shift > 0.0 && p.min_x + shift < 1.0) {
                Projected copy = p;
                for (auto& point : copy.points) {
                    point.first += shift;
                }
                copy.min_x += shift;
                copy.max_x += shift;
                out.push_back(std::move(copy));
            }
        }
        out.push_back(std::move(p));
    }
    return out;
}

TilePixels rasterize(const std::vector<Projected>& rings, const LandStyle& style, TileId id,
                     int size) {
    TilePixels out;
    out.size = size;
    out.rgba.resize(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4U);
    const double world = std::ldexp(static_cast<double>(size), id.z); // pixels across the world
    const double left = static_cast<double>(id.x) * size;
    const double top = static_cast<double>(id.y) * size;
    std::vector<const Projected*> near;
    for (const Projected& ring : rings) {
        if (ring.max_y * world >= top && ring.min_y * world <= top + size) {
            near.push_back(&ring);
        }
    }
    std::vector<double> crossings;
    for (int row = 0; row < size; ++row) {
        const double y = (top + row + 0.5) / world;
        crossings.clear();
        for (const Projected* ring : near) {
            const auto& pts = ring->points;
            for (std::size_t i = 0, j = pts.size() - 1; i < pts.size(); j = i++) {
                const auto [xi, yi] = pts[i];
                const auto [xj, yj] = pts[j];
                if ((yi > y) != (yj > y)) {
                    crossings.push_back((xi + (y - yi) / (yj - yi) * (xj - xi)) * world - left);
                }
            }
        }
        std::ranges::sort(crossings);
        std::size_t next = 0;
        bool inside = false;
        std::uint8_t* pixel = &out.rgba[static_cast<std::size_t>(row) * size * 4U];
        for (int col = 0; col < size; ++col, pixel += 4) {
            while (next < crossings.size() && crossings[next] <= col + 0.5) {
                inside = !inside;
                ++next;
            }
            const MapColor& color = inside ? style.land : style.water;
            pixel[0] = color.r;
            pixel[1] = color.g;
            pixel[2] = color.b;
            pixel[3] = color.a;
        }
    }
    return out;
}

} // namespace

TileSource land_source(std::string attribution, int tile_size) {
    TileSource source;
    source.url_template = "land://{z}/{x}/{y}";
    source.attribution = std::move(attribution);
    source.min_zoom = 0;
    source.max_zoom = 12;
    source.tile_size = tile_size;
    return source;
}

TileFetcher land_fetcher(std::vector<LandRing> rings, LandStyle style) {
    auto data = std::make_shared<const std::vector<Projected>>(project(rings));
    return [data = std::move(data), style](const TileRequest& request,
                                           const runtime::CancellationToken&, TileFetchDone done) {
        done({TileFetchStatus::Ok, rasterize(*data, style, request.id, request.tile_size)});
    };
}

} // namespace tessera::ui::map
