// SPDX-License-Identifier: MIT
//
// The text engine's implementation of ChartTextBackend (docs/design/chart-text.md): HarfBuzz
// shaping and FreeType glyph rasterization of one font face, the same pair the scene text renderer
// uses, so a chart label measures and looks like the text around it. Library tessera_chart_text;
// the chart itself (tessera_chart) does not depend on it.
//
// The font size is rounded to whole pixels (the glyph rasterizer works at integer sizes) and glyph
// origins keep a quarter-pixel fraction, so the advance reported by width() is the advance drawn.
// Like the engine's face, it is not safe to use from two threads at once.

#pragma once

#include "tessera/ui/chart/chart_text.hpp"
#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/glyph_raster.hpp"
#include "tessera/ui/text/harfbuzz_shaper.hpp"

namespace tessera::ui::chart {

class FontChartTextBackend final : public ChartTextBackend {
public:
    // `face` must be valid (FontFace::load_from_file / load_from_memory).
    explicit FontChartTextBackend(text::FontFace face);

    [[nodiscard]] float width(std::string_view utf8, float px) const override;
    [[nodiscard]] float ascent(float px) const override;
    [[nodiscard]] float descent(float px) const override;
    [[nodiscard]] ChartTextBitmap rasterize(std::string_view utf8, float px) const override;

private:
    text::FontFace face_;
    text::HarfBuzzShaper shaper_;
    text::GlyphRasterizer rasterizer_;
};

} // namespace tessera::ui::chart
