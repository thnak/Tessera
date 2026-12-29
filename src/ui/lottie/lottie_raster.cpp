// SPDX-License-Identifier: MIT

#include "lottie_raster.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/resources.hpp"

#include <cstddef>
#include <exception>

namespace tessera::ui::lottie {

namespace rhi = rendering::rhi;

LottieRaster::LottieRaster() = default;
LottieRaster::~LottieRaster() = default;

rhi::Texture* LottieRaster::update(rhi::Device& device, rendering::path::LottieAnimation& animation,
                                   double frame, rendering::path::LottieFit fit,
                                   std::uint32_t width, std::uint32_t height) {
    const bool sized = texture_ != nullptr && texture_->extent().width == width &&
                       texture_->extent().height == height;
    if (sized && frame == frame_ && fit == fit_) {
        return texture_.get();
    }
    try {
        pixels_.resize(std::size_t{width} * height * 4U);
        if (!animation.render(static_cast<float>(frame), width, height, fit, pixels_)) {
            return nullptr;
        }
        if (!sized) {
            rhi::TextureDesc desc;
            desc.extent = {width, height};
            desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
            desc.filter = rhi::Filter::Linear;
            texture_ = device.create_texture(desc);
        }
        texture_->write_region(rhi::TextureRegion{0, 0, width, height}, pixels_.data(),
                               std::size_t{width} * 4U);
    } catch (const std::exception&) {
        texture_.reset(); // a lost device uploads again after recovery
        return nullptr;
    }
    frame_ = frame;
    fit_ = fit;
    return texture_.get();
}

void LottieRaster::reset() noexcept {
    texture_.reset();
    frame_ = -1.0;
}

} // namespace tessera::ui::lottie
