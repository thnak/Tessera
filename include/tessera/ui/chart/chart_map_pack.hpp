// SPDX-License-Identifier: MIT
//
// The geometry pack of the map chart family (docs/design/chart-map-family.md section 3): the
// geometry registry, the tile layout registry and the named places arcs and bubbles refer to, kept
// together so a chart names them by id. A pack is built into the application and never downloaded.
// `map_sample_pack()` is a tiny original pack (an invented archipelago, its children and its tile
// tables) for tests, the gallery and examples; it is not a real-world dataset.

#pragma once

#include "tessera/ui/chart/chart_map_geo.hpp"
#include "tessera/ui/chart/chart_map_hex.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

// A named point: an arc endpoint or a bubble anchor.
struct MapPlace {
    std::string key;
    std::string name;
    MapLonLat at;
};

struct MapPack {
    MapGeometryRegistry geometries;
    MapTileLayoutRegistry layouts;
    std::vector<MapPlace> places;

    [[nodiscard]] const MapPlace* place(std::string_view key) const noexcept;
};

// The invented sample archipelago "isles": nine regions (ALD BRN COR DUN EMB FAL GLE HAR IVY, one
// with an island and one with a lake), the child geometry "isles-ald" (four districts) that ALD
// drills into, the tile layouts "isles-hex" and "isles-pixel" keyed like the regions, and six
// harbours. Built once; the same object is returned every call.
[[nodiscard]] std::shared_ptr<const MapPack> map_sample_pack();

// The centre of a region's largest outer ring (bounding-box middle), in longitude and latitude.
[[nodiscard]] MapLonLat map_region_center(const MapRegion& region) noexcept;

} // namespace tessera::ui::chart
