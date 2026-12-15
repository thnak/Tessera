// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/computed_value.hpp"
#include "tessera/ui/style/parser.hpp"
#include "tessera/ui/style/property_id.hpp"

#include <string>
#include <utility>

namespace tessera::ui::style::registry_detail {

// Builds an expanded longhand declaration and preserves a typed inline scalar when the longhand
// is the same property (ADR-085 slice 6). Extracted from property_registry.cpp so the TU stays
// within the source-size budget.
inline Declaration make_declaration(const Declaration& source, std::string property,
                                    std::string value) {
    Declaration result{std::move(property), std::move(value), source.important, source.offset};
    if (source.typed.tag != ValueTag::None && property_id(result.property) == source.typed.id) {
        result.typed = source.typed;
    }
    return result;
}

} // namespace tessera::ui::style::registry_detail
