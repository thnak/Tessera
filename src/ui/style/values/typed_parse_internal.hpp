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

} // namespace tessera::ui::style::detail
