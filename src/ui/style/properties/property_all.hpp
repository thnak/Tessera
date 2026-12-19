// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/properties/property_registry.hpp"

#include <span>
#include <string_view>

// The `all` shorthand the property registry delegates (issue #1311).
namespace tessera::ui::style {

// True for the five CSS-wide keywords `all` accepts (any case, trimmed).
[[nodiscard]] bool is_css_wide_keyword(std::string_view value);

// `all: initial | inherit | unset | revert | revert-layer` expands to that keyword on every
// registered longhand except `direction` (CSS Cascade 4 section 3.1.1 excludes it, and
// `unicode-bidi`, which is not registered) and the `-webkit-` aliases (they fold to a longhand
// already in the list). Custom properties are not touched, as in CSS. Any other
// value drops the declaration with a diagnostic: `all` takes no value of its own.
[[nodiscard]] PropertyExpansionResult
expand_all_shorthand(const Declaration& declaration, std::span<const std::string_view> longhands);

} // namespace tessera::ui::style
