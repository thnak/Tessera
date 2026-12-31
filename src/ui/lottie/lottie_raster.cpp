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

void LottieRaster::accept(std::vector<std::uint8_t>& pixels, const LottieRasterKey& key) noexcept {
    pixels_.swap(pixels);
    width_ = key.width;
    height_ = key.height;
    key_ = key;
    stale_ = true;
}

void LottieRaster::skip(const LottieRasterKey& key) noexcept {
    key_ = key;
}

rhi::Texture* LottieRaster::texture(rhi::Device& device) {
    if (pixels_.empty()) {
        return nullptr;
    }
    const bool sized = texture_ != nullptr && texture_->extent().width == width_ &&
                       texture_->extent().height == height_;
    if (sized && !stale_) {
        return texture_.get();
    }
    try {
        if (!sized) {
            rhi::TextureDesc desc;
            desc.extent = {width_, height_};
            desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
            desc.filter = rhi::Filter::Linear;
            texture_ = device.create_texture(desc);
        }
        texture_->write_region(rhi::TextureRegion{0, 0, width_, height_}, pixels_.data(),
                               std::size_t{width_} * 4U);
    } catch (const std::exception&) {
        texture_.reset(); // a lost device uploads again after recovery
        return nullptr;
    }
    stale_ = false;
    return texture_.get();
}

void LottieRaster::drop_texture() noexcept {
    texture_.reset();
}

void LottieRaster::reset() noexcept {
    texture_.reset();
    pixels_ = {};
    width_ = 0;
    height_ = 0;
    stale_ = false;
    key_ = {};
}

} // namespace tessera::ui::lottie
