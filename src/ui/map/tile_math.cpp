// SPDX-License-Identifier: MIT

#include "tessera/ui/map/tile_math.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::map {

namespace {
constexpr double kPi = 3.14159265358979323846;
}

double world_size(double zoom, int tile_size) noexcept {
    return static_cast<double>(tile_size) * std::exp2(zoom);
}

double clamp_latitude(double lat) noexcept {
    if (std::isnan(lat)) {
        return 0.0;
    }
    return std::clamp(lat, -kMaxMercatorLatitude, kMaxMercatorLatitude);
}

double wrap_longitude(double lng) noexcept {
    if (!std::isfinite(lng)) {
        return 0.0;
    }
    double w = std::fmod(lng + 180.0, 360.0);
    if (w < 0.0) {
        w += 360.0;
    }
    return w - 180.0;
}

WorldPoint project(LatLng p, double zoom, int tile_size) noexcept {
    const double size = world_size(zoom, tile_size);
    const double lat = clamp_latitude(p.lat) * kPi / 180.0;
    const double x = (wrap_longitude(p.lng) + 180.0) / 360.0;
    const double y = 0.5 - std::log(std::tan(kPi / 4.0 + lat / 2.0)) / (2.0 * kPi);
    return {x * size, y * size};
}

LatLng unproject(WorldPoint p, double zoom, int tile_size) noexcept {
    const double size = world_size(zoom, tile_size);
    const double lng = p.x / size * 360.0 - 180.0;
    const double n = kPi * (1.0 - 2.0 * p.y / size);
    const double lat = std::atan(std::sinh(n)) * 180.0 / kPi;
    return {clamp_latitude(lat), wrap_longitude(lng)};
}

std::int64_t tiles_per_axis(int z) noexcept {
    return std::int64_t{1} << std::clamp(z, 0, kMaxTileZoom);
}

std::int32_t wrap_tile_x(std::int64_t x, int z) noexcept {
    const std::int64_t n = tiles_per_axis(z);
    std::int64_t w = x % n;
    if (w < 0) {
        w += n;
    }
    return static_cast<std::int32_t>(w);
}

bool tile_row_valid(std::int64_t y, int z) noexcept {
    return y >= 0 && y < tiles_per_axis(z);
}

std::uint64_t tile_key(TileId id) noexcept {
    return (static_cast<std::uint64_t>(id.z & 0xFF) << 56) |
           ((static_cast<std::uint64_t>(static_cast<std::uint32_t>(id.x)) & 0x0FFFFFFFULL) << 28) |
           (static_cast<std::uint64_t>(static_cast<std::uint32_t>(id.y)) & 0x0FFFFFFFULL);
}

TileId parent_tile(TileId id) noexcept {
    if (id.z <= 0) {
        return id;
    }
    return {id.z - 1, id.x >> 1, id.y >> 1};
}

} // namespace tessera::ui::map
