// SPDX-License-Identifier: MIT

// The software compositor (docs/design/map-component.md section 6): tiles, parent-tile fallback,
// markers and focus ring into an RGBA8 image. Integer arithmetic for placement and sampling, so a
// given view produces the same bytes on every host. The image is what the surface uploads to a
// texture; it is also what the golden compares.

#pragma once

#include "tessera/ui/map/marker_layer.hpp"
#include "tessera/ui/map/tile_cache.hpp"
#include "tessera/ui/map/tile_source.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace tessera::ui::map {

struct MapImage {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
    void resize(int w, int h) {
        width = w;
        height = h;
        rgba.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4U, 0);
    }
};

struct MapStyle {
    MapColor background{226, 222, 214, 255};
    MapColor missing_tile{208, 204, 196, 255};
    MapColor marker_ring{255, 255, 255, 255};
    MapColor focus_ring{20, 90, 220, 255};
};

struct RasterStats {
    std::uint32_t tiles_drawn = 0;    // from the requested level
    std::uint32_t tiles_fallback = 0; // from a coarser ancestor
    std::uint32_t tiles_missing = 0;  // placeholder only
    std::uint32_t markers_drawn = 0;
};

// The tiles of `source`'s level for the view, in draw order (centre first); the loader's wanted
// list is this list's ids.
void plan_tiles(const MapViewport& view, const TileSource& source, std::vector<VisibleTile>& out);

// Draws the whole view. `image` is resized to the viewport when it differs.
RasterStats compose_map(const MapViewport& view, const TileSource& source, TileCache& cache,
                        const MarkerLayer& markers, std::optional<std::uint32_t> focused_marker,
                        const MapStyle& style, MapImage& image);

} // namespace tessera::ui::map
