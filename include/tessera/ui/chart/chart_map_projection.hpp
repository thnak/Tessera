// SPDX-License-Identifier: MIT
//
// Map projections for the map chart family (docs/design/chart-map-family.md section 2). Pure math:
// longitude/latitude in degrees in, planar unit-sphere coordinates out, y growing downwards (screen
// order). No clock, no locale, no allocation. Hidden points (the far side of the orthographic
// globe, outside a conic's domain) project to nullopt rather than to a wrong place.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"

#include <cstdint>
#include <optional>
#include <span>

namespace tessera::ui::chart {

enum class MapProjectionKind : std::uint8_t {
    Mercator,        // conformal; latitude clamped to +-kMapMaxMercatorLatitude
    Equirectangular, // plate carree
    EqualArea,       // Lambert cylindrical: areas are true, shapes are stretched near the poles
    Albers,          // equal-area conic with two standard parallels
    Orthographic,    // globe seen from (center_lon, center_lat); the camera is the rotation
};

inline constexpr double kMapMaxMercatorLatitude = 85.0511287798066;

struct MapLonLat {
    double lon = 0.0; // degrees
    double lat = 0.0;
    [[nodiscard]] friend bool operator==(const MapLonLat&, const MapLonLat&) = default;
};

struct MapXY {
    double x = 0.0;
    double y = 0.0; // grows downwards
};

struct MapProjectionSpec {
    MapProjectionKind kind = MapProjectionKind::Mercator;
    double center_lon = 0.0;  // the central meridian; the globe's rotation about the pole
    double center_lat = 0.0;  // Albers origin latitude; the globe's tilt
    double parallel_1 = 29.5; // Albers standard parallels
    double parallel_2 = 45.5;
};

// Projects a point. Longitudes wrap, latitudes are clamped to [-90, 90] (Mercator: its limit); a
// non-finite input gives nullopt.
[[nodiscard]] std::optional<MapXY> map_project(const MapProjectionSpec& spec, MapLonLat p) noexcept;

// The inverse; nullopt for a planar point that is outside the projection's domain (outside the
// globe disc, an Albers point beyond the cone). Round-trips map_project inside the domain.
[[nodiscard]] std::optional<MapLonLat> map_unproject(const MapProjectionSpec& spec,
                                                     MapXY p) noexcept;

// Wraps a longitude to [-180, 180).
[[nodiscard]] double map_wrap_longitude(double lon) noexcept;

// A planar-to-pixel transform: uniform scale plus offset, so shapes keep their aspect.
struct MapTransform {
    double scale = 1.0;
    double offset_x = 0.0;
    double offset_y = 0.0;
    [[nodiscard]] rendering::path::PointF apply(MapXY p) const noexcept {
        return {static_cast<float>(p.x * scale + offset_x),
                static_cast<float>(p.y * scale + offset_y)};
    }
};

// The transform that fits the projected extent of `points` inside `area` shrunk by `padding`,
// centred. Points that do not project are ignored; with none left the identity-in-area transform
// (scale 1, centred on the area) is returned.
[[nodiscard]] MapTransform map_fit(const MapProjectionSpec& spec, std::span<const MapLonLat> points,
                                   const rendering::rhi::Rect& area, float padding = 0.0f) noexcept;

} // namespace tessera::ui::chart
