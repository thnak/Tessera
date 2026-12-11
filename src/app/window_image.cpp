// SPDX-License-Identifier: MIT

#include "window_image.hpp"

#include <cstdint>
#include <exception>

namespace tessera::app::detail {

namespace {

// The same bounds the per-node paint caches use: a window keeps a few dozen images resident,
// bounded by entries and bytes so a gallery of large photos cannot grow the cache without limit.
constexpr std::uint32_t kMaxDecodeEntries = 64;
constexpr std::uint64_t kMaxDecodeBytes = 32ULL * 1024ULL * 1024ULL;
constexpr std::uint32_t kMaxTextureEntries = 64;
constexpr std::uint64_t kMaxTextureBytes = 64ULL * 1024ULL * 1024ULL;

} // namespace

ImageStack::ImageStack(rhi::Device& device, rhi::TextureFormat format,
                       const ui::assets::AssetBundle* assets)
    : assets_(assets),
      format_(format) {
    // A null bundle still gets the caches: network images (#1300) decode through them, and an
    // asset source then simply fails as missing.
    rendering::image::ImageTextureCacheConfig config;
    config.max_entries = kMaxTextureEntries;
    config.max_bytes = kMaxTextureBytes;
    // D2 rule (same as the vector path): UNORM for UNORM targets keeps the authored bytes and
    // deterministic goldens; sRGB for sRGB targets so sampling and the attachment round-trip.
    config.format = format;
    try {
        rendering::image::ImageDecodeCacheConfig decode_config;
        decode_config.max_entries = kMaxDecodeEntries;
        decode_config.max_bytes = kMaxDecodeBytes;
        decoded_ = std::make_unique<rendering::image::ImageDecodeCache>(decode_config);
        textures_ = std::make_unique<rendering::image::ImageTextureCache>(device, config);
    } catch (const std::exception&) {
        decoded_.reset();
        textures_.reset();
        return;
    }
}

ui::paint::ImagePaintConfig ImageStack::config(float device_scale) {
    ui::paint::ImagePaintConfig config;
    if (textures_ == nullptr) {
        return config;
    }
    config.bundle = assets_;
    config.decoded = decoded_.get();
    config.textures = textures_.get();
    config.device_scale = device_scale;
    config.texture_format = format_;
    return config;
}

} // namespace tessera::app::detail
