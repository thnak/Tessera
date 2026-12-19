// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/typed_tables.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

// The aggregate family of a registered longhand, or `None` when the property is scalar/string.
[[nodiscard]] AggregateKind aggregate_kind_for(PropertyId property) noexcept;

// Parses `text` as the value of `kind`; nullopt for `none`, invalid text and holes (`var()`,
// `calc()`, relative units) so those keep the text fallback.
[[nodiscard]] std::optional<AggregateValue>
parse_aggregate_value(AggregateKind kind, std::string_view text, bool count = true);

[[nodiscard]] std::optional<BoxShadowListValue> parse_box_shadow_list(std::string_view text);

[[nodiscard]] std::optional<TextShadowListValue> parse_text_shadow_list(std::string_view text);

// Parses `text` as an aggregate of `kind` and interns it into `table`; nullopt for text outside the
// grammar (the table is left unchanged).
[[nodiscard]] std::optional<std::uint32_t> parse_and_intern(AggregateTable& table,
                                                            AggregateKind kind,
                                                            std::string_view text,
                                                            bool count = true);

} // namespace tessera::ui::style
