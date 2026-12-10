// SPDX-License-Identifier: MIT

#include "tessera/harness/image_compare.hpp"
#include "tessera/ui/chart/chart_export_png.hpp"

#include <cstddef>
#include <utility>

namespace tessera::ui::chart {

namespace {

template<class Raster>
std::expected<std::string, std::string> encode_raster(const Raster& raster,
                                                      rendering::path::Rgba8 background) {
    harness::RgbaImage image;
    image.width = raster.width();
    image.height = raster.height();
    image.rgba.assign(raster.pixels().begin(), raster.pixels().end());
    if (background.a > 0) {
        // Source-over onto an opaque background, integer arithmetic so the bytes are exact.
        for (std::size_t i = 0; i + 3 < image.rgba.size(); i += 4) {
            const unsigned a = image.rgba[i + 3];
            image.rgba[i] = static_cast<std::uint8_t>(
                (image.rgba[i] * a + background.r * (255U - a) + 127U) / 255U);
            image.rgba[i + 1] = static_cast<std::uint8_t>(
                (image.rgba[i + 1] * a + background.g * (255U - a) + 127U) / 255U);
            image.rgba[i + 2] = static_cast<std::uint8_t>(
                (image.rgba[i + 2] * a + background.b * (255U - a) + 127U) / 255U);
            image.rgba[i + 3] = 255;
        }
    }
    auto encoded = harness::encode_png(image);
    if (!encoded.has_value()) {
        return std::unexpected(encoded.error().message);
    }
    return std::move(*encoded);
}

} // namespace

std::expected<std::string, std::string> chart_export_png(const OptionsChartRaster& raster,
                                                         rendering::path::Rgba8 background) {
    return encode_raster(raster, background);
}

std::expected<std::string, std::string> map_export_png(const MapChartRaster& raster,
                                                       rendering::path::Rgba8 background) {
    return encode_raster(raster, background);
}

} // namespace tessera::ui::chart
