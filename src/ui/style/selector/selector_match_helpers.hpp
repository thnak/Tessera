// SPDX-License-Identifier: MIT

#pragma once

// Attribute and structural-index helpers of selector matching, split out of selector_match.cpp
// (which is at the 500-line source-size limit) so host/slotted boundary matching can grow there
// without crossing it.

#include "tessera/ui/style/selector/selector.hpp"

#include <cstddef>
#include <string_view>

namespace tessera::ui::style {

struct StyleNode;

namespace detail {

[[nodiscard]] bool match_attribute(const AttributeSelector& selector, const StyleNode& node);
[[nodiscard]] bool parse_nth(std::string_view argument, int& a, int& b);
[[nodiscard]] bool matches_nth(int a, int b, int index);
[[nodiscard]] int child_index(const StyleNode& node);
[[nodiscard]] bool is_first_of_type(const StyleNode& node);
[[nodiscard]] bool is_last_of_type(const StyleNode& node);

} // namespace detail
} // namespace tessera::ui::style
