// SPDX-License-Identifier: MIT

// The map viewport (docs/design/map-component.md section 2): centre, fractional zoom and pixel
// size, with screen/geo conversion, anchored zoom, pan, clamping and the visible tile set. North is
// always up (no rotation or pitch in the raster map). Pure value type, no allocation except the
// caller's output vector.

#pragma once

#include "tessera/ui/map/tile_math.hpp"

#include <cstddef>
#include <vector>

namespace tessera::ui::map {

struct ScreenPoint {
    double x = 0.0;
    double y = 0.0;
};

// One tile to draw: `id` has a wrapped column; (column, row) is the unwrapped grid position the
// screen rectangle belongs to, so the copy of the world next to the antimeridian lands in place.
// The integer rectangle uses the same edge formula for neighbours, so tiles never leave seams.
struct VisibleTile {
    TileId id;
    std::int64_t column = 0;
    std::int64_t row = 0;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0; // [x0, x1) x [y0, y1) in view pixels, unclipped
};

struct MapViewport {
    LatLng center{0.0, 0.0};
    double zoom = 2.0;
    double width = 256.0;
    double height = 256.0;
    int tile_size = 256;
    double min_zoom = 0.0;
    double max_zoom = 19.0;

    // Applies the limits: finite values, zoom in [min_zoom, max_zoom] (and no smaller than what
    // makes the world cover the view vertically), latitude inside the Mercator range, longitude
    // wrapped, the view never past a pole.
    void clamp() noexcept;

    [[nodiscard]] ScreenPoint to_screen(LatLng p) const noexcept;
    [[nodiscard]] LatLng to_lat_lng(ScreenPoint p) const noexcept;

    // Moves the content by (dx, dy) screen pixels (a drag): the centre goes the other way.
    void pan_by(double dx, double dy) noexcept;
    // Sets the zoom keeping the geographic point under `anchor` where it is.
    void zoom_about(double new_zoom, ScreenPoint anchor) noexcept;
    // Centre and zoom so [south_west, north_east] fits with `padding` pixels around it.
    void fit_bounds(LatLng south_west, LatLng north_east, double padding) noexcept;

    // The integer zoom level whose tiles are drawn: round(zoom) inside [source_min, source_max].
    [[nodiscard]] int tile_zoom(int source_min, int source_max) const noexcept;
    // Appends the tiles that intersect the view at tile level `z`, nearest to the centre first,
    // at most `max_tiles`. Rows outside the world are skipped; columns wrap.
    void visible_tiles(int z, std::vector<VisibleTile>& out, std::size_t max_tiles = 512) const;
};

} // namespace tessera::ui::map
