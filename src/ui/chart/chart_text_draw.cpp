// SPDX-License-Identifier: MIT
//
// Compositing of chart text runs into the retained chart image. All arithmetic that decides a byte
// is integer (Q16 fixed point for the rotation, integer source-over), so the image is identical on
// every host regardless of how the compiler contracts floating point.

#include "tessera/ui/chart/chart_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace tessera::ui::chart {
namespace {

constexpr std::int64_t kOne = 65536;

struct Trig {
    std::int64_t cos_q = kOne;
    std::int64_t sin_q = 0;
};

// Q16 cosine and sine of a clockwise angle in degrees, exact for multiples of 90.
Trig make_trig(float degrees) {
    const double d = static_cast<double>(degrees);
    if (std::fmod(d, 90.0) == 0.0) {
        const auto quarter = static_cast<int>(((std::llround(d / 90.0) % 4) + 4) % 4);
        constexpr std::int64_t cos_table[4] = {kOne, 0, -kOne, 0};
        constexpr std::int64_t sin_table[4] = {0, kOne, 0, -kOne};
        return {cos_table[quarter], sin_table[quarter]};
    }
    constexpr double kPi = 3.14159265358979323846;
    const double r = d * kPi / 180.0;
    return {std::llround(std::cos(r) * static_cast<double>(kOne)),
            std::llround(std::sin(r) * static_cast<double>(kOne))};
}

// Source-over of `color` at `coverage` (0..255) onto a straight-alpha pixel.
void blend(std::uint8_t* dst, const rendering::path::Rgba8& color, unsigned coverage) {
    const unsigned sa = (coverage * color.a + 127U) / 255U;
    if (sa == 0U) {
        return;
    }
    const unsigned da = dst[3];
    if (sa == 255U || da == 0U) {
        dst[0] = color.r;
        dst[1] = color.g;
        dst[2] = color.b;
        dst[3] = static_cast<std::uint8_t>(sa);
        return;
    }
    const unsigned inv = 255U - sa;
    const unsigned out_a = sa + (da * inv + 127U) / 255U;
    const unsigned denom = out_a * 255U;
    const unsigned src[3] = {color.r, color.g, color.b};
    for (int i = 0; i < 3; ++i) {
        const unsigned num = src[i] * sa * 255U + static_cast<unsigned>(dst[i]) * da * inv;
        dst[i] = static_cast<std::uint8_t>((num + denom / 2U) / denom);
    }
    dst[3] = static_cast<std::uint8_t>(out_a);
}

unsigned sample(const ChartTextBitmap& b, std::int64_t col, std::int64_t row) {
    if (col < 0 || row < 0 || col >= static_cast<std::int64_t>(b.width) ||
        row >= static_cast<std::int64_t>(b.height)) {
        return 0U;
    }
    return b.coverage[static_cast<std::size_t>(row) * b.width + static_cast<std::size_t>(col)];
}

void draw_run(const ChartTextBackend& backend, const ChartTextRun& run,
              std::span<std::uint8_t> pixels, std::uint32_t width, std::uint32_t height) {
    if (run.text.empty() || run.color.a == 0 || !std::isfinite(run.x) || !std::isfinite(run.y)) {
        return;
    }
    const ChartTextBitmap bmp = backend.rasterize(run.text, run.px);
    if (bmp.coverage.empty() ||
        bmp.coverage.size() < static_cast<std::size_t>(bmp.width) * bmp.height) {
        return;
    }
    const float advance = backend.width(run.text, run.px);
    const float shift = run.anchor == ChartTextAnchor::Middle ? -advance * 0.5f
                        : run.anchor == ChartTextAnchor::End  ? -advance
                                                              : 0.0f;
    const std::int64_t off = std::llround(static_cast<double>(shift));
    const std::int64_t ax = std::llround(static_cast<double>(run.x));
    const std::int64_t ay = std::llround(static_cast<double>(run.y));
    const Trig t = make_trig(run.rotation);
    const double cos_d = static_cast<double>(t.cos_q) / static_cast<double>(kOne);
    const double sin_d = static_cast<double>(t.sin_q) / static_cast<double>(kOne);

    // Bounding box of the rotated bitmap, clipped to the image.
    const double u0 = static_cast<double>(off - bmp.origin_x);
    const double u1 = u0 + static_cast<double>(bmp.width);
    const double v0 = static_cast<double>(-bmp.origin_y);
    const double v1 = v0 + static_cast<double>(bmp.height);
    double min_x = 1e30;
    double max_x = -1e30;
    double min_y = 1e30;
    double max_y = -1e30;
    for (const double u : {u0, u1}) {
        for (const double v : {v0, v1}) {
            const double x = static_cast<double>(ax) + u * cos_d - v * sin_d;
            const double y = static_cast<double>(ay) + u * sin_d + v * cos_d;
            min_x = std::min(min_x, x);
            max_x = std::max(max_x, x);
            min_y = std::min(min_y, y);
            max_y = std::max(max_y, y);
        }
    }
    const auto x_begin = static_cast<std::int64_t>(std::max(0.0, std::floor(min_x) - 1.0));
    const auto y_begin = static_cast<std::int64_t>(std::max(0.0, std::floor(min_y) - 1.0));
    const auto x_end =
        static_cast<std::int64_t>(std::min(static_cast<double>(width), std::ceil(max_x) + 1.0));
    const auto y_end =
        static_cast<std::int64_t>(std::min(static_cast<double>(height), std::ceil(max_y) + 1.0));

    for (std::int64_t y = y_begin; y < y_end; ++y) {
        for (std::int64_t x = x_begin; x < x_end; ++x) {
            const std::int64_t dx = x * kOne + kOne / 2 - ax * kOne;
            const std::int64_t dy = y * kOne + kOne / 2 - ay * kOne;
            const std::int64_t u = (dx * t.cos_q + dy * t.sin_q) >> 16;
            const std::int64_t v = (dy * t.cos_q - dx * t.sin_q) >> 16;
            const std::int64_t bx = u - off * kOne + bmp.origin_x * kOne - kOne / 2;
            const std::int64_t by = v + bmp.origin_y * kOne - kOne / 2;
            const std::int64_t c0 = bx >> 16;
            const std::int64_t r0 = by >> 16;
            const std::int64_t fx = bx & (kOne - 1);
            const std::int64_t fy = by & (kOne - 1);
            std::int64_t acc = 0;
            if (fx == 0 && fy == 0) {
                acc = static_cast<std::int64_t>(sample(bmp, c0, r0)) * kOne * kOne;
            } else {
                const std::int64_t top =
                    static_cast<std::int64_t>(sample(bmp, c0, r0)) * (kOne - fx) +
                    static_cast<std::int64_t>(sample(bmp, c0 + 1, r0)) * fx;
                const std::int64_t bottom =
                    static_cast<std::int64_t>(sample(bmp, c0, r0 + 1)) * (kOne - fx) +
                    static_cast<std::int64_t>(sample(bmp, c0 + 1, r0 + 1)) * fx;
                acc = top * (kOne - fy) + bottom * fy;
            }
            const auto coverage = static_cast<unsigned>((acc + (kOne * kOne) / 2) >> 32);
            if (coverage == 0U) {
                continue;
            }
            const std::size_t at =
                (static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)) * 4U;
            blend(pixels.data() + at, run.color, std::min(coverage, 255U));
        }
    }
}

} // namespace

void draw_chart_text(const ChartTextBackend& backend, std::span<const ChartTextRun> runs,
                     std::span<std::uint8_t> pixels, std::uint32_t width, std::uint32_t height) {
    if (width == 0 || height == 0 ||
        pixels.size() < static_cast<std::size_t>(width) * height * 4U) {
        return;
    }
    for (const ChartTextRun& run : runs) {
        draw_run(backend, run, pixels, width, height);
    }
}

} // namespace tessera::ui::chart
