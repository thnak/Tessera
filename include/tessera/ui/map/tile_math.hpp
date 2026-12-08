// SPDX-License-Identifier: MIT

// Web-Mercator tile math (docs/design/map-component.md section 2). World pixels at zoom z live in
// [0, tile_size * 2^z) on both axes, x grows east, y grows south, as the XYZ ("slippy") scheme.
// Everything here is pure and allocation-free; zoom may be fractional.

#pragma once

#include <cstdint>

namespace tessera::ui::map {

inline constexpr double kMaxMercatorLatitude = 85.0511287798066;
inline constexpr int kMaxTileZoom = 24;

struct LatLng {
    double lat = 0.0;
    double lng = 0.0;
    [[nodiscard]] friend bool operator==(const LatLng&, const LatLng&) = default;
};

struct WorldPoint {
    double x = 0.0;
    double y = 0.0;
};

struct TileId {
    int z = 0;
    std::int32_t x = 0;
    std::int32_t y = 0;
    [[nodiscard]] friend bool operator==(const TileId&, const TileId&) = default;
};

// Size of the whole world in pixels at `zoom`.
[[nodiscard]] double world_size(double zoom, int tile_size) noexcept;
// Clamps to the Mercator limit (+-85.0511 degrees); a NaN becomes 0.
[[nodiscard]] double clamp_latitude(double lat) noexcept;
// Wraps to [-180, 180); a NaN becomes 0.
[[nodiscard]] double wrap_longitude(double lng) noexcept;

[[nodiscard]] WorldPoint project(LatLng p, double zoom, int tile_size) noexcept;
[[nodiscard]] LatLng unproject(WorldPoint p, double zoom, int tile_size) noexcept;

// Tiles per axis at integer zoom `z` (2^z).
[[nodiscard]] std::int64_t tiles_per_axis(int z) noexcept;
// Wraps a tile column around the antimeridian into [0, 2^z).
[[nodiscard]] std::int32_t wrap_tile_x(std::int64_t x, int z) noexcept;
// Rows do not wrap: a row outside [0, 2^z) has no tile.
[[nodiscard]] bool tile_row_valid(std::int64_t y, int z) noexcept;

// Stable 64-bit key for caches: z in the top bits, then x, then y.
[[nodiscard]] std::uint64_t tile_key(TileId id) noexcept;
// The tile that covers `id` one level up (z - 1); a z-0 tile is its own parent.
[[nodiscard]] TileId parent_tile(TileId id) noexcept;

} // namespace tessera::ui::map
