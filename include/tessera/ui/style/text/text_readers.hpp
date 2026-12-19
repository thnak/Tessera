// SPDX-License-Identifier: MIT
//
// Boundary readers for the string path allowed on hand-built scenes and raw/hole fallbacks
// (ADR-086 slice 86f). Production computed styles carry typed values and aggregates; a consumer
// in a hot pass that has no typed value calls these readers here in the style library instead of
// parsing text itself, so the parser family stays at the boundary.

#pragma once

#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/query/media_query.hpp"
#include "tessera/ui/style/text/list_style.hpp"
#include "tessera/ui/style/values/aggregate_values.hpp"
#include "tessera/ui/style/values/blend_mode.hpp"
#include "tessera/ui/style/values/clip_path_values.hpp"
#include "tessera/ui/style/values/outline_values.hpp"
#include "tessera/ui/style/values/svg_paint_values.hpp"

#include <cstdint>
#include <optional>
#include <string_view>

namespace tessera::ui::style {

// Parses `text` as the aggregate family `kind` (the same parse the prepared aggregate table uses).
[[nodiscard]] std::optional<AggregateValue> aggregate_value_from_text(AggregateKind kind,
                                                                      std::string_view text);

[[nodiscard]] ColorParseResult color_from_text(std::string_view text);
[[nodiscard]] ClipPathValueResult clip_path_value_from_text(std::string_view text);
[[nodiscard]] BlendMode blend_mode_from_text(std::string_view text) noexcept;
[[nodiscard]] MediaQueryParseResult media_query_list_from_text(std::string_view text);
[[nodiscard]] std::optional<ListStyleType> list_style_type_from_text(std::string_view text);
[[nodiscard]] std::optional<ListStyleImage> list_style_image_from_text(std::string_view text);
[[nodiscard]] std::optional<float> outline_width_from_text(std::string_view text);
[[nodiscard]] std::optional<float> outline_offset_from_text(std::string_view text);
[[nodiscard]] std::optional<float> stroke_width_from_text(std::string_view text);
[[nodiscard]] std::optional<SvgStrokeLineCap> stroke_linecap_from_text(std::string_view text);

} // namespace tessera::ui::style
