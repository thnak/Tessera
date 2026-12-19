// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/ui/style/syntax/parser.hpp"

#include <string>
#include <string_view>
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

// Legacy declarations V1 accepts and ignores without a diagnostic (issue #1883): the font smoothing
// hints have no effect on this renderer's rasterizer, and `clip: rect(...)` is the legacy half of
// the visually-hidden idiom whose other half (`position: absolute`, a 1px box, `overflow: hidden`)
// already hides the box; the VisuallyHidden component ships exactly that. Not registered, so there
// is no computed value; `@supports` still answers true.
inline bool is_ignored_legacy_property(std::string_view property) {
    return property == "-webkit-font-smoothing" || property == "-moz-osx-font-smoothing" ||
           property == "clip";
}

} // namespace tessera::ui::style::registry_detail
