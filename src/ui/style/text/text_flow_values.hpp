// SPDX-License-Identifier: MIT
//
// The value grammar of the line-breaking properties (docs/design/text-line-flow.md):
// overflow-wrap, word-break, hyphens, text-wrap, text-indent and line-clamp. One predicate serves
// the declaration validator and `@supports`, so the two cannot disagree.

#pragma once

#include <string>
#include <string_view>

namespace tessera::ui::style {

[[nodiscard]] bool is_text_flow_property(std::string_view property);

// True when `value` is a value this release accepts for `property` (any case, edges trimmed).
[[nodiscard]] bool text_flow_value_valid(std::string_view property, std::string_view value);

[[nodiscard]] std::string text_flow_message(std::string_view property);

} // namespace tessera::ui::style
