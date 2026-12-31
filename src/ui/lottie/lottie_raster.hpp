// SPDX-License-Identifier: MIT
//
// The texture a `LottieBinding` draws: the last frame the worker rasterized, uploaded once. The
// pixels are kept, so a lost device uploads again without rasterizing.

#pragma once

#include "lottie_job.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace tessera::rendering::rhi {
class Device;
class Texture;
} // namespace tessera::rendering::rhi

namespace tessera::ui::lottie {

class LottieRaster final {
public:
    LottieRaster();
    ~LottieRaster();
    LottieRaster(const LottieRaster&) = delete;
    LottieRaster& operator=(const LottieRaster&) = delete;

    // Takes the pixels of `key` and hands the buffer it held back for the next raster.
    void accept(std::vector<std::uint8_t>& pixels, const LottieRasterKey& key) noexcept;
    // Records that `key` cannot be drawn, so it is not asked for again; the last frame stays.
    void skip(const LottieRasterKey& key) noexcept;
    // The frame last accepted or skipped.
    [[nodiscard]] const LottieRasterKey& key() const noexcept {
        return key_;
    }

    // The texture of the last accepted frame, uploaded if it is not there yet. Null before the
    // first one and when the upload fails.
    [[nodiscard]] rendering::rhi::Texture* texture(rendering::rhi::Device& device);
    // A lost device: the next `texture` uploads again.
    void drop_texture() noexcept;
    // Another document or a detach: frees the texture and the pixels.
    void reset() noexcept;

private:
    std::unique_ptr<rendering::rhi::Texture> texture_;
    std::vector<std::uint8_t> pixels_;
    std::uint32_t width_ = 0; // of `pixels_`
    std::uint32_t height_ = 0;
    bool stale_ = false; // `pixels_` are newer than the texture
    LottieRasterKey key_;
};

} // namespace tessera::ui::lottie
