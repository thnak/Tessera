// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/style/syntax/parser.hpp"

#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace tessera::ui::style::detail {

// Copies `source` into `destination` preserving entry order and therefore every index: the
// destination must be empty for the copied indices to stay valid.
inline void copy_typed_tables(TypedTables& destination, const TypedTables& source) {
    for (std::uint32_t i = 0; i < source.keywords.size(); ++i) {
        (void)destination.keywords.intern(source.keywords.text(i));
    }
    for (std::uint32_t i = 0; i < source.colors.size(); ++i) {
        (void)destination.colors.intern(source.colors.at(i));
    }
    for (std::uint32_t i = 0; i < source.aggregates.size(); ++i) {
        const AggregateTable::Entry& entry = source.aggregates.at(i);
        (void)destination.aggregates.intern(entry.kind, entry.text, entry.value);
    }
}

[[nodiscard]] inline bool typed_tables_equal(const TypedTables& lhs, const TypedTables& rhs) {
    if (lhs.keywords.size() != rhs.keywords.size() || lhs.colors.size() != rhs.colors.size() ||
        lhs.aggregates.size() != rhs.aggregates.size()) {
        return false;
    }
    for (std::uint32_t i = 0; i < lhs.keywords.size(); ++i) {
        if (lhs.keywords.text(i) != rhs.keywords.text(i)) {
            return false;
        }
    }
    for (std::uint32_t i = 0; i < lhs.colors.size(); ++i) {
        if (std::memcmp(&lhs.colors.at(i), &rhs.colors.at(i), sizeof(ColorRgba)) != 0) {
            return false;
        }
    }
    return lhs.aggregates.equals(rhs.aggregates);
}

// Re-expresses a typed value in `destination`'s tables above `source`, returning an untyped value
// when the source index is outside its table.
[[nodiscard]] inline ComputedValue
remap_typed_value(const ComputedValue& value, const TypedTables& source, TypedTables& destination) {
    if (value.tag == ValueTag::None) {
        return ComputedValue{};
    }
    ComputedValue remapped = value;
    if (value.tag == ValueTag::Keyword) {
        if (value.payload >= source.keywords.size()) {
            return ComputedValue{};
        }
        remapped.payload = destination.keywords.intern(source.keywords.text(value.payload));
    } else if (value.tag == ValueTag::Color) {
        if (value.payload >= source.colors.size()) {
            return ComputedValue{};
        }
        remapped.payload = destination.colors.intern(source.colors.at(value.payload));
    } else if (value.tag == ValueTag::Ref) {
        if (value.payload >= source.aggregates.size()) {
            return ComputedValue{};
        }
        const AggregateTable::Entry& entry = source.aggregates.at(value.payload);
        remapped.payload = destination.aggregates.intern(entry.kind, entry.text, entry.value);
    }
    return remapped;
}

inline void remap_declarations(std::vector<Declaration>& declarations, const TypedTables& source,
                               TypedTables& destination) {
    for (Declaration& declaration : declarations) {
        declaration.typed = remap_typed_value(declaration.typed, source, destination);
    }
}

} // namespace tessera::ui::style::detail
