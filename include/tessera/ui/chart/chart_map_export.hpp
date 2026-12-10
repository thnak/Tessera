// SPDX-License-Identifier: MIT
//
// Export of a map chart (docs/design/chart-map-family.md section 12), the map sibling of
// chart_export.hpp: the final picture as a standalone SVG and the data as CSV, both pure functions
// of the spec, the pack and the drilldown state (no animation frame, no clock). The PNG of a map
// is `map_export_png` in chart_export_png.hpp (it needs the image codec).
//
//   map_to_svg  region and tile polygons, bubbles, arcs, markers and the legend swatches as paths
//               and circles, title, breadcrumb, legend and count text as <text> (only with a text
//               backend, as for the raster); title and description for accessibility;
//   map_to_csv  the data table (regions, places or flows) as CSV, RFC 4180 quoting, a text cell
//               that starts with = + - or @ guarded against spreadsheet formula injection.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/chart/chart_map.hpp"

#include <cstdint>
#include <string>

namespace tessera::ui::chart {

struct MapSvgOptions {
    // Painted under the map when its alpha is above 0; transparent leaves the SVG transparent.
    rendering::path::Rgba8 background{0, 0, 0, 0};
    std::string label; // the accessible name; empty uses the title, or "<kind> map"
};

[[nodiscard]] std::string map_to_svg(const MapSpec& spec, const MapPack& pack,
                                     const MapDrillState& drill, std::uint32_t width,
                                     std::uint32_t height, const ChartTextContext& text = {},
                                     const MapSvgOptions& options = {});

[[nodiscard]] std::string map_to_csv(const MapSpec& spec, const MapPack& pack,
                                     char separator = ',');

} // namespace tessera::ui::chart
