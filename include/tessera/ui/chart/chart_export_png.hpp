// SPDX-License-Identifier: MIT
//
// PNG export of an options chart (docs/design/chart-export.md): the retained raster, which is what
// the chart looks like, encoded as PNG. Library tessera_chart_export_png (it needs the harness
// image codec, so tessera_chart itself stays codec-free).

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/chart/chart_map_raster.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <expected>
#include <string>

namespace tessera::ui::chart {

// The PNG bytes of `raster` as drawn by its last update() (call update() first). When
// `background` has alpha above 0 the chart is composited over it, giving an opaque image;
// otherwise the straight alpha of the raster is kept. An error string when the encoder fails.
[[nodiscard]] std::expected<std::string, std::string>
chart_export_png(const OptionsChartRaster& raster,
                 rendering::path::Rgba8 background = {0, 0, 0, 0});

// The same for a map chart: the PNG of its retained raster as drawn by the last update().
[[nodiscard]] std::expected<std::string, std::string>
map_export_png(const MapChartRaster& raster, rendering::path::Rgba8 background = {0, 0, 0, 0});

} // namespace tessera::ui::chart
