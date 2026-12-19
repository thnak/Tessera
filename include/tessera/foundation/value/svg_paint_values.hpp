// SPDX-License-Identifier: MIT
//
// SVG paint grammars for `Path` (issue #1883 slice 6): `fill`, `stroke`, `stroke-width` and
// `stroke-linecap`. Shared by the declaration validator, `@supports` and the paint pass so the
// registry and the consumer never disagree.

#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace tessera::ui::style {

// Keywords of `stroke-linecap`; the paint pass maps them to `rendering::path::LineCap`.
enum class SvgStrokeLineCap : std::uint8_t { butt = 0, round = 1, square = 2 };

// `stroke-width`: a non-negative px length or bare number (a bare number is a px length in V1);
// other units, percentages and `calc()` are rejected. `/` is never accepted.
[[nodiscard]] std::optional<float> parse_stroke_width(std::string_view text);

// `stroke-linecap`: butt, round or square.
[[nodiscard]] std::optional<SvgStrokeLineCap> parse_stroke_linecap(std::string_view text);

} // namespace tessera::ui::style
