// SPDX-License-Identifier: MIT
//
// SVG paint grammars for `Path` (issue #1883 slice 6, extended by issue #1322): `fill`, `stroke`,
// `stroke-width`, `stroke-linecap`, `stroke-dasharray` and `stroke-dashoffset`. Shared by the
// declaration validator, `@supports` and the paint pass so the registry and the consumer never
// disagree.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace tessera::ui::style {

// Keywords of `stroke-linecap`; the paint pass maps them to `rendering::path::LineCap`.
enum class SvgStrokeLineCap : std::uint8_t { butt = 0, round = 1, square = 2 };

// A bounded `stroke-dasharray` value: alternating on/off lengths in px. `none` parses to a
// zero-count (solid) value. The bound matches the paint pass's fixed stack buffer; a longer list is
// rejected with a diagnostic rather than truncated.
inline constexpr std::size_t kMaxSvgDashEntries = 16;

struct SvgDashArray {
    std::array<float, kMaxSvgDashEntries> lengths{};
    std::size_t count = 0;

    [[nodiscard]] bool operator==(const SvgDashArray&) const = default;
};

// `stroke-width`: a non-negative px length or bare number (a bare number is a px length in V1);
// other units, percentages and `calc()` are rejected. `/` is never accepted.
[[nodiscard]] std::optional<float> parse_stroke_width(std::string_view text);

// `stroke-linecap`: butt, round or square.
[[nodiscard]] std::optional<SvgStrokeLineCap> parse_stroke_linecap(std::string_view text);

// `stroke-dashoffset`: a finite px length or bare number. Unlike `stroke-width`, SVG allows a
// negative offset (it moves the pattern backwards).
[[nodiscard]] std::optional<float> stroke_dashoffset_from_text(std::string_view text);

// `stroke-dasharray`: `none` or one or more non-negative px lengths or bare numbers, separated by
// whitespace and/or commas (SVG 1.1 section 13.5.3). More than `kMaxSvgDashEntries` entries is
// rejected.
[[nodiscard]] std::optional<SvgDashArray> stroke_dasharray_from_text(std::string_view text);

} // namespace tessera::ui::style
