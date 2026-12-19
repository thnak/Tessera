// SPDX-License-Identifier: MIT
//
// Boundary readers for CSS text held by a hand-built style (ADR-086 slice 86f). Production computed
// styles carry typed values and aggregates; a consumer in a hot pass that has no typed value (a
// test or tool scene that stored text) calls these instead of parsing text itself. The parsers
// are in the style `color` and `values` areas, which readers of a style do not link: each parser
// installs itself from its own translation unit when that unit is linked, so a program that holds
// text values (it linked the parser to create them) reads them, and a program that links no parser
// has no text values and reads nothing here. Installing is a pointer store; a read is a pointer
// load and one indirect call on a cold path.

#pragma once

#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/blend_mode.hpp"
#include "tessera/foundation/value/clip_path_values.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/outline_values.hpp"
#include "tessera/foundation/value/svg_paint_values.hpp"

#include <optional>
#include <string_view>

namespace tessera::ui::style {

using AggregateTextParser = std::optional<AggregateValue> (*)(AggregateKind, std::string_view);
using ColorTextParser = ColorParseResult (*)(std::string_view);
using ClipPathTextParser = ClipPathValueResult (*)(std::string_view);

void install_aggregate_text_parser(AggregateTextParser parser) noexcept;
void install_color_text_parser(ColorTextParser parser) noexcept;
void install_clip_path_text_parser(ClipPathTextParser parser) noexcept;

// Parses `text` as the aggregate family `kind`; nullopt when no parser is linked or the text is
// outside the grammar.
[[nodiscard]] std::optional<AggregateValue> aggregate_value_from_text(AggregateKind kind,
                                                                      std::string_view text);
// A colour parse; `ok` is false when no parser is linked.
[[nodiscard]] ColorParseResult color_from_text(std::string_view text);
// A clip-path parse; `invalid` is set when no parser is linked.
[[nodiscard]] ClipPathValueResult clip_path_value_from_text(std::string_view text);

// The keyword and px-length grammars that need no parser (the foundation owns them): the same
// boundary names so a hot pass reads every raw-text fallback through one spelling.
[[nodiscard]] inline BlendMode blend_mode_from_text(std::string_view text) noexcept {
    return parse_blend_mode(text);
}
[[nodiscard]] inline std::optional<float> outline_width_from_text(std::string_view text) {
    return parse_outline_width(text);
}
[[nodiscard]] inline std::optional<float> outline_offset_from_text(std::string_view text) {
    return parse_outline_offset(text);
}
[[nodiscard]] inline std::optional<float> stroke_width_from_text(std::string_view text) {
    return parse_stroke_width(text);
}
[[nodiscard]] inline std::optional<SvgStrokeLineCap>
stroke_linecap_from_text(std::string_view text) {
    return parse_stroke_linecap(text);
}

} // namespace tessera::ui::style
