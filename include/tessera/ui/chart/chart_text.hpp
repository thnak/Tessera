// SPDX-License-Identifier: MIT
//
// Chart text (docs/design/chart-text.md): the units that put words on a chart image.
//
//  - Number formatting: format_chart_number / format_chart_label turn a value into a label
//  (decimals,
//    thousands, compact K/M, prefix, suffix, or a hook for a datetime formatter). Pure,
//    locale-free.
//  - ChartTextBackend: the seam to the text engine. It measures a run and rasterizes it into an
//  8-bit
//    coverage bitmap. tessera_chart has no text dependency; FontChartTextBackend
//    (chart_text_font.hpp, library tessera_chart_text) implements it with the engine's HarfBuzz
//    shaper and FreeType glyph rasterizer, and tests implement it with a deterministic block font.
//  - ChartTextRun and draw_chart_text: a positioned run (anchor, baseline, rotation) composited
//  into
//    the chart's retained straight-alpha RGBA8 image. Integer-only blending, so the bytes do not
//    depend on the host's floating point contraction.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/chart/chart_text_options.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

// The text of `value` under `format`. A non-finite value gives an empty string (a gap has no
// label). `auto_decimals` is the digit count used when format.number.decimals is -1 and the format
// is not compact (trailing zeros are then trimmed). Negative zero prints as "0".
[[nodiscard]] std::string format_chart_number(double value, const ChartNumberFormat& format,
                                              int auto_decimals = 2);
[[nodiscard]] std::string format_chart_label(double value, const ChartLabelFormat& format,
                                             int auto_decimals = 2);

// The fraction digits (0..6) needed to show the spacing of `ticks` exactly: 0 for 10, 20, 30; 1 for
// 0.5, 1.0, 1.5; 2 for 0.25 steps. Fewer than two ticks give 0.
[[nodiscard]] int chart_tick_decimals(std::span<const double> ticks);

// The first `count` code points of `utf8` (invalid bytes count as one each), never splitting a
// sequence.
[[nodiscard]] std::string_view chart_utf8_prefix(std::string_view utf8, std::size_t count) noexcept;
[[nodiscard]] std::size_t chart_utf8_length(std::string_view utf8) noexcept;

// A rasterized run: coverage in row-major 8-bit, with the pen origin (the start of the baseline)
// at (origin_x, origin_y) inside the bitmap. Empty for a run with no ink (spaces).
struct ChartTextBitmap {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::int32_t origin_x = 0;
    std::int32_t origin_y = 0;
    std::vector<std::uint8_t> coverage;
};

// The text engine as the chart sees it. `px` is the font size in raster pixels (a chart scales its
// font sizes by the device scale before asking). Implementations are deterministic and need not be
// thread-safe.
class ChartTextBackend {
public:
    virtual ~ChartTextBackend() = default;
    // Advance of the run in pixels.
    [[nodiscard]] virtual float width(std::string_view utf8, float px) const = 0;
    // Distance from the baseline up to the line top, and down to the line bottom (both positive).
    [[nodiscard]] virtual float ascent(float px) const = 0;
    [[nodiscard]] virtual float descent(float px) const = 0;
    [[nodiscard]] virtual ChartTextBitmap rasterize(std::string_view utf8, float px) const = 0;
};

enum class ChartTextAnchor : std::uint8_t { Start, Middle, End };

// One positioned run. (x, y) is the anchor on the baseline: Start puts the first pen position
// there, Middle the centre of the advance, End the last. `rotation` turns the run about the
// anchor, in degrees, clockwise positive (the y axis points down), so -90 reads upward.
struct ChartTextRun {
    std::string text;
    float x = 0.0f;
    float y = 0.0f;
    float px = 12.0f;
    ChartTextAnchor anchor = ChartTextAnchor::Start;
    float rotation = 0.0f;
    rendering::path::Rgba8 color{0, 0, 0, 255};
};

// Composites the runs, in order, over `pixels` (straight-alpha RGBA8, `width` x `height`, tightly
// packed) with source-over. The anchor and the anchor offset are rounded to whole pixels so axis
// aligned text is crisp; other rotations sample the coverage bilinearly. Pixels outside the image
// are clipped.
void draw_chart_text(const ChartTextBackend& backend, std::span<const ChartTextRun> runs,
                     std::span<std::uint8_t> pixels, std::uint32_t width, std::uint32_t height);

} // namespace tessera::ui::chart
