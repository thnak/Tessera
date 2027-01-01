// SPDX-License-Identifier: MIT
//
// An offline tile source over polygons the app supplies (docs/design/map-component.md section 3):
// a real world map with no provider, key or network. Tessera bundles no geography; the app brings
// the rings (for example the public-domain Natural Earth land set) and its credit line. Rings are
// latitude/longitude, implicitly closed, filled even-odd, so a lake is a ring inside a ring. An
// edge takes the short way round, so a ring may cross the antimeridian, and a ring that encircles
// the globe (Antarctica) is closed along its pole.

#pragma once

#include "tessera/ui/map/marker_layer.hpp"
#include "tessera/ui/map/tile_source.hpp"

#include <memory>
#include <string>
#include <vector>

namespace tessera::ui::map {

using LandRing = std::vector<LatLng>;

struct LandStyle {
    MapColor water{191, 214, 226, 255};
    MapColor land{236, 232, 222, 255};
};

[[nodiscard]] TileSource land_source(std::string attribution, int tile_size = 256);

// Rasterizes tiles from `rings` inside the request (on the UI thread), which suits coarse world
// data (the 1:110m land set is about 5000 points). Wrap it in a worker for finer data.
[[nodiscard]] TileFetcher land_fetcher(std::vector<LandRing> rings, LandStyle style = {});

} // namespace tessera::ui::map
