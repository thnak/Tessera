// SPDX-License-Identifier: MIT
//
// Boundary readers for the string path allowed on hand-built scenes and raw/hole fallbacks
// (ADR-086 slice 86f): the media-query and list-style text a hot pass has no typed value for. The
// colour, aggregate and clip-path readers are `tessera/foundation/value/value_codec.hpp` (their
// parsers are not linked by the readers of a style); the keyword grammars that need no parser are
// the same header. Production computed styles carry typed values.

#pragma once

#include "tessera/ui/style/query/media_query.hpp"
#include "tessera/ui/style/text/list_style.hpp"

#include <optional>
#include <string_view>

namespace tessera::ui::style {

[[nodiscard]] MediaQueryParseResult media_query_list_from_text(std::string_view text);
[[nodiscard]] std::optional<ListStyleType> list_style_type_from_text(std::string_view text);
[[nodiscard]] std::optional<ListStyleImage> list_style_image_from_text(std::string_view text);

} // namespace tessera::ui::style
