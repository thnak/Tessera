// SPDX-License-Identifier: MIT
//
// Prepare-time scalar parsing without the author-text parse counters: only the registry's typed
// initial table uses it (ADR-085 slice 4). Internal header.

#pragma once

#include "tessera/foundation/value/typed_tables.hpp"

#include <optional>
#include <string_view>

namespace tessera::ui::style::detail {

[[nodiscard]] std::optional<ComputedValue>
parse_typed_default_value(PropertyId property, std::string_view text, TypedTables& tables);

// The longhands whose value may be a context-dependent math function.
[[nodiscard]] bool takes_length_math(PropertyId property) noexcept;

// Keeps the math function `text` as a compiled program in `tables`; nullopt when it is malformed or
// mixes a percentage into a property with no basis for one at computed-value time.
[[nodiscard]] std::optional<ComputedValue> parse_length_math_value(PropertyId property,
                                                                   std::string_view text,
                                                                   TypedTables& tables, bool count,
                                                                   bool inline_values);

} // namespace tessera::ui::style::detail
