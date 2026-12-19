// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/typed_tables.hpp"

#include <string>

namespace tessera::ui::style {

// The readable CSS text of a typed value against its tables (ADR-085 slice 7e). A `Keyword`,
// `Color` or `Ref` payload needs its sheet tables; a null table cannot name one and yields empty.
[[nodiscard]] std::string derived_value_text(const ComputedValue& value, const TypedTables* tables);

// Semantic equality across two table spaces: sheet and inline tables index the same keyword,
// colour or aggregate differently, so compare meanings rather than raw payload indices.
[[nodiscard]] bool same_typed_semantics(const ComputedValue& left, const TypedTables* left_tables,
                                        const ComputedValue& right,
                                        const TypedTables* right_tables);

// Rebases a typed value from one table space onto another without reparsing: a table-backed
// keyword/colour/aggregate from a different sheet (or with no destination table) becomes its
// self-contained inline form; scalars and already-inline values pass through unchanged.
[[nodiscard]] ComputedValue rebase_typed_value(ComputedValue value, const TypedTables* source,
                                               const TypedTables* destination);

} // namespace tessera::ui::style
