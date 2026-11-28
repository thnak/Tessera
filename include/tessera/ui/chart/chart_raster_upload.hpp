// SPDX-License-Identifier: MIT
//
// Uploads the bands a chart raster update rewrote into an RHI texture with Texture::write_region,
// so streaming a sample re-uploads a few columns, not the image. Header-only: the only dependency
// is the RHI texture interface.

#pragma once

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/texture_region.hpp"
#include "tessera/ui/chart/chart_raster.hpp"

#include <cstddef>
#include <cstdint>

namespace tessera::ui::chart {

// `pixels` is the raster's RGBA8 image (stride width * 4). The texture must be width x height
// RGBA8 with one level and one sample.
inline void upload_chart_raster(rendering::rhi::Texture& texture, const std::uint8_t* pixels,
                                std::uint32_t width, std::uint32_t height,
                                const ChartRasterUpdate& update) {
    const std::size_t pitch = static_cast<std::size_t>(width) * 4U;
    for (std::uint32_t i = 0; i < update.band_count; ++i) {
        const ChartColumnBand& band = update.bands[i];
        texture.write_region(rendering::rhi::TextureRegion{band.x, 0, band.width, height},
                             pixels + static_cast<std::size_t>(band.x) * 4U, pitch);
    }
}

} // namespace tessera::ui::chart
