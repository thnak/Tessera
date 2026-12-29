// SPDX-License-Identifier: MIT
//
// The texture a `LottieBinding` draws: the frame last rasterized, uploaded once and kept until the
// frame, the fit or the size changes.

#pragma once

#include "tessera/rendering/path/lottie_animation.hpp"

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

    // The texture holding `frame`; a frame already there costs nothing. Null when the frame cannot
    // be rendered or uploaded.
    [[nodiscard]] rendering::rhi::Texture* update(rendering::rhi::Device& device,
                                                  rendering::path::LottieAnimation& animation,
                                                  double frame, rendering::path::LottieFit fit,
                                                  std::uint32_t width, std::uint32_t height);
    // Drops the texture: another document, a detach or a lost device.
    void reset() noexcept;

private:
    std::unique_ptr<rendering::rhi::Texture> texture_;
    std::vector<std::uint8_t> pixels_;
    double frame_ = -1.0;
    rendering::path::LottieFit fit_ = rendering::path::LottieFit::contain;
};

} // namespace tessera::ui::lottie
