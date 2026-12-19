// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/syntax/parser.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::style::registry_detail {

// Helpers the registry's expanders share (split out of property_registry.cpp at the source-size
// hard limit): whitespace components of a value at nesting depth 0, outside quotes.
[[nodiscard]] std::vector<std::string_view> split_components(std::string_view value);

[[nodiscard]] StyleDiagnostic invalid_shorthand(const Declaration& declaration,
                                                std::string_view property, std::string message);

} // namespace tessera::ui::style::registry_detail
