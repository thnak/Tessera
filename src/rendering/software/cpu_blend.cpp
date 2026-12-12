// SPDX-License-Identifier: MIT
//
// `mix-blend-mode` for the CPU layer twin (offscreen-layers.md section 5.2g). The layer pair
// recovers the premultiplied colour P and alpha A exactly as cpu_layer.hpp documents; the
// destination is opaque, so the backdrop straight colour is its own pixel and the isolated
// composite (gpu::composite_blend with ab = 1) is
//   out = (1 - opacity * A) * backdrop + opacity * A * B(backdrop, source)
// evaluated per pixel through the one blend table the GPU shader mirrors, so the CPU goldens and
// the lavapipe golden measure each other.

#include "tessera/rendering/gpu/blend_mode.hpp"
#include "tessera/rendering/software/cpu_blend.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace tessera::rendering::software {
namespace {

bool same_size(const CpuCanvas& a, const CpuCanvas& b) {
    return a.width() == b.width() && a.height() == b.height();
}

// Alpha in 0..255 of the pixel at byte offset `index`, the same recovery cpu_layer.cpp uses.
int layer_alpha(const std::uint8_t* black, const std::uint8_t* white) {
    const int spread = (white[0] - black[0]) + (white[1] - black[1]) + (white[2] - black[2]);
    return std::clamp(255 - (spread + (spread >= 0 ? 1 : -1)) / 3, 0, 255);
}

std::uint8_t to_byte(float value) {
    return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 255.0f)));
}

} // namespace

void composite_blend_layer(CpuCanvas& destination, const CpuCanvas& black, const CpuCanvas& white,
                           const rhi::Rect& region, float opacity, gpu::LayerBlendMode mode) {
    if (!same_size(destination, black) || !same_size(destination, white) || region.width <= 0.0f ||
        region.height <= 0.0f || opacity <= 0.0f) {
        return;
    }
    opacity = std::min(opacity, 1.0f);
    const std::uint32_t width = destination.width();
    const std::uint32_t height = destination.height();
    const auto first_x = static_cast<std::int64_t>(std::max(0.0f, std::ceil(region.x - 0.5f)));
    const auto first_y = static_cast<std::int64_t>(std::max(0.0f, std::ceil(region.y - 0.5f)));
    const auto last_x = std::min<std::int64_t>(
        width, static_cast<std::int64_t>(std::ceil(region.x + region.width - 0.5f)));
    const auto last_y = std::min<std::int64_t>(
        height, static_cast<std::int64_t>(std::ceil(region.y + region.height - 0.5f)));
    for (std::int64_t y = first_y; y < last_y; ++y) {
        for (std::int64_t x = first_x; x < last_x; ++x) {
            const std::size_t index = (static_cast<std::size_t>(y) * width + x) * 4;
            const int alpha_byte = layer_alpha(&black.pixels()[index], &white.pixels()[index]);
            if (alpha_byte == 0) {
                continue; // nothing drawn: every blend keeps the backdrop
            }
            const float as = static_cast<float>(alpha_byte) / 255.0f * opacity;
            const float straight[3] = {
                std::min(static_cast<float>(black.pixels()[index]) / 255.0f /
                             std::max(static_cast<float>(alpha_byte) / 255.0f, 1.0e-6f),
                         1.0f),
                std::min(static_cast<float>(black.pixels()[index + 1]) / 255.0f /
                             std::max(static_cast<float>(alpha_byte) / 255.0f, 1.0e-6f),
                         1.0f),
                std::min(static_cast<float>(black.pixels()[index + 2]) / 255.0f /
                             std::max(static_cast<float>(alpha_byte) / 255.0f, 1.0e-6f),
                         1.0f)};
            std::uint8_t* out = &destination.pixels()[index];
            const gpu::StraightPixel blended = gpu::blend_pixels(
                gpu::StraightPixel{static_cast<float>(out[0]) / 255.0f,
                                   static_cast<float>(out[1]) / 255.0f,
                                   static_cast<float>(out[2]) / 255.0f, 1.0f},
                gpu::StraightPixel{straight[0], straight[1], straight[2], as}, mode);
            const float colour[3] = {blended.r, blended.g, blended.b};
            for (std::size_t channel = 0; channel < 3; ++channel) {
                const float backdrop_value = static_cast<float>(out[channel]);
                out[channel] =
                    to_byte((1.0f - as) * backdrop_value + as * colour[channel] * 255.0f);
            }
            out[3] = 255;
        }
    }
}

} // namespace tessera::rendering::software
