// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_text_font.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace tessera::ui::chart {
namespace {

// The whole-pixel size the glyph rasterizer works at.
std::uint16_t pixel_size(float px) {
    return static_cast<std::uint16_t>(std::clamp(std::lround(px), 1L, 512L));
}

text::TextStyle style_for(float px) {
    text::TextStyle style;
    style.font_size = static_cast<float>(pixel_size(px));
    return style;
}

struct Placed {
    text::GlyphBitmap bitmap;
    std::int32_t x = 0; // left edge relative to the pen origin
    std::int32_t y = 0; // top edge relative to the baseline (down positive)
};

} // namespace

FontChartTextBackend::FontChartTextBackend(text::FontFace face)
    : face_(face),
      shaper_(face),
      rasterizer_(std::move(face)) {}

float FontChartTextBackend::width(std::string_view utf8, float px) const {
    return shaper_.shape(utf8, style_for(px)).advance;
}

float FontChartTextBackend::ascent(float px) const {
    const text::FontFaceMetrics m = face_.design_metrics();
    return m.units_per_em == 0
               ? 0.0f
               : static_cast<float>(m.ascender) * static_cast<float>(pixel_size(px)) /
                     static_cast<float>(m.units_per_em);
}

float FontChartTextBackend::descent(float px) const {
    const text::FontFaceMetrics m = face_.design_metrics();
    return m.units_per_em == 0
               ? 0.0f
               : static_cast<float>(std::abs(m.descender)) * static_cast<float>(pixel_size(px)) /
                     static_cast<float>(m.units_per_em);
}

ChartTextBitmap FontChartTextBackend::rasterize(std::string_view utf8, float px) const {
    ChartTextBitmap out;
    const text::ShapedRun run = shaper_.shape(utf8, style_for(px));
    std::vector<Placed> placed;
    float pen = 0.0f;
    std::int32_t min_x = 0;
    std::int32_t min_y = 0;
    std::int32_t max_x = 0;
    std::int32_t max_y = 0;
    bool any = false;
    for (const text::Glyph& g : run.glyphs) {
        const float origin = pen + g.x_offset;
        const auto whole = static_cast<std::int32_t>(std::floor(origin));
        const auto step = static_cast<std::uint8_t>(
            std::min(static_cast<int>((origin - static_cast<float>(whole)) * text::kSubpixelSteps),
                     text::kSubpixelSteps - 1));
        pen += g.advance;
        Placed p;
        p.bitmap =
            rasterizer_.rasterize_glyph(g.id, pixel_size(px), text::GlyphHinting::Font, step);
        if (p.bitmap.coverage.empty() || p.bitmap.width == 0 || p.bitmap.height == 0) {
            continue;
        }
        p.x = whole + p.bitmap.bearing_x;
        p.y = -p.bitmap.bearing_y - static_cast<std::int32_t>(std::lround(g.y_offset));
        const auto right = p.x + static_cast<std::int32_t>(p.bitmap.width);
        const auto bottom = p.y + static_cast<std::int32_t>(p.bitmap.height);
        min_x = any ? std::min(min_x, p.x) : p.x;
        min_y = any ? std::min(min_y, p.y) : p.y;
        max_x = any ? std::max(max_x, right) : right;
        max_y = any ? std::max(max_y, bottom) : bottom;
        any = true;
        placed.push_back(std::move(p));
    }
    if (!any) {
        return out;
    }
    out.width = static_cast<std::uint32_t>(max_x - min_x);
    out.height = static_cast<std::uint32_t>(max_y - min_y);
    out.origin_x = -min_x;
    out.origin_y = -min_y;
    out.coverage.assign(static_cast<std::size_t>(out.width) * out.height, 0);
    for (const Placed& p : placed) {
        for (std::uint32_t row = 0; row < p.bitmap.height; ++row) {
            for (std::uint32_t col = 0; col < p.bitmap.width; ++col) {
                const std::size_t dst =
                    static_cast<std::size_t>(p.y - min_y + static_cast<std::int32_t>(row)) *
                        out.width +
                    static_cast<std::size_t>(p.x - min_x + static_cast<std::int32_t>(col));
                const unsigned sum =
                    out.coverage[dst] + p.bitmap.coverage[row * p.bitmap.width + col];
                out.coverage[dst] = static_cast<std::uint8_t>(std::min(sum, 255U));
            }
        }
    }
    return out;
}

} // namespace tessera::ui::chart
