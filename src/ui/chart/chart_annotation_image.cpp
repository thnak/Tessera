// SPDX-License-Identifier: MIT
//
// The image compositor of the annotation layout (chart_annotation_layout.hpp): integer-only
// bilinear sampling and straight-alpha source-over into the retained image.

#include "tessera/ui/chart/chart_annotation_layout.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

using rendering::rhi::Rect;

namespace {

std::uint8_t lerp8(unsigned a, unsigned b, unsigned t256) noexcept {
    return static_cast<std::uint8_t>((a * (256U - t256) + b * t256 + 128U) >> 8U);
}

// Straight-alpha source-over of one source pixel (already bilinearly sampled) into dst.
void over(std::uint8_t* dst, const std::uint8_t src[4]) noexcept {
    const unsigned sa = src[3];
    if (sa == 0U) {
        return;
    }
    const unsigned da = dst[3];
    const unsigned out_a = sa * 255U + da * (255U - sa); // scaled by 255
    for (int ch = 0; ch < 3; ++ch) {
        const unsigned num = src[ch] * sa * 255U + dst[ch] * da * (255U - sa);
        dst[ch] = static_cast<std::uint8_t>((num + out_a / 2U) / out_a);
    }
    dst[3] = static_cast<std::uint8_t>((out_a + 127U) / 255U);
}

void sample(const ChartAnnotationBitmap& b, float u, float v, std::uint8_t out[4]) noexcept {
    const float fx = std::clamp(u - 0.5f, 0.0f, static_cast<float>(b.width - 1));
    const float fy = std::clamp(v - 0.5f, 0.0f, static_cast<float>(b.height - 1));
    const auto x0 = static_cast<std::uint32_t>(fx);
    const auto y0 = static_cast<std::uint32_t>(fy);
    const std::uint32_t x1 = std::min(x0 + 1U, b.width - 1U);
    const std::uint32_t y1 = std::min(y0 + 1U, b.height - 1U);
    const auto tx = static_cast<unsigned>((fx - static_cast<float>(x0)) * 256.0f);
    const auto ty = static_cast<unsigned>((fy - static_cast<float>(y0)) * 256.0f);
    const auto at = [&](std::uint32_t x, std::uint32_t y) {
        return b.rgba.data() + (static_cast<std::size_t>(y) * b.width + x) * 4U;
    };
    for (int ch = 0; ch < 4; ++ch) {
        const unsigned top = lerp8(at(x0, y0)[ch], at(x1, y0)[ch], tx);
        const unsigned bottom = lerp8(at(x0, y1)[ch], at(x1, y1)[ch], tx);
        out[ch] = lerp8(top, bottom, ty);
    }
}

} // namespace

void draw_chart_annotation_images(std::span<std::uint8_t> pixels, std::uint32_t width,
                                  std::uint32_t height,
                                  std::span<const ChartAnnotationImageDraw> images) {
    if (pixels.size() < static_cast<std::size_t>(width) * height * 4U) {
        return;
    }
    for (const ChartAnnotationImageDraw& image : images) {
        const ChartAnnotationBitmap* b = image.bitmap.get();
        const Rect& d = image.dest;
        if (b == nullptr || b->width == 0 || b->height == 0 || !(d.width > 0.0f) ||
            !(d.height > 0.0f) ||
            b->rgba.size() != static_cast<std::size_t>(b->width) * b->height * 4U) {
            continue;
        }
        const auto x0 = static_cast<std::int64_t>(std::max(0.0f, std::floor(d.x)));
        const auto y0 = static_cast<std::int64_t>(std::max(0.0f, std::floor(d.y)));
        const auto x1 = static_cast<std::int64_t>(
            std::min(static_cast<float>(width), std::ceil(d.x + d.width)));
        const auto y1 = static_cast<std::int64_t>(
            std::min(static_cast<float>(height), std::ceil(d.y + d.height)));
        for (std::int64_t y = y0; y < y1; ++y) {
            const float v =
                (static_cast<float>(y) + 0.5f - d.y) / d.height * static_cast<float>(b->height);
            for (std::int64_t x = x0; x < x1; ++x) {
                const float u =
                    (static_cast<float>(x) + 0.5f - d.x) / d.width * static_cast<float>(b->width);
                std::uint8_t src[4];
                sample(*b, u, v, src);
                over(pixels.data() +
                         (static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)) * 4U,
                     src);
            }
        }
    }
}

} // namespace tessera::ui::chart
