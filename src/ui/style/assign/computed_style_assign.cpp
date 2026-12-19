// SPDX-License-Identifier: MIT
//
// The writers of a computed style that take CSS text: each parses the text into a typed value
// (ADR-085 slice 7b) and falls back to the raw text when it is not a scalar, keyword, colour or
// aggregate. They are here, not in the `computed` area, because parsing is: a reader of a style
// never writes text, so it does not link the value parsers. A program that calls `set` (a test,
// the cascade) links this area.

#include "tessera/foundation/value/property_id.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui::style {

void ComputedStyle::set(std::string property, std::string value) {
    set_normalized(normalize_property(property), std::move(value));
}

void ComputedStyle::set_normalized(std::string_view normalized, std::string value) {
    if (!is_custom_name(normalized)) {
        const PropertyId id = property_id(normalized);
        if (id != PropertyId::Count) {
            if (const auto parsed = parse_inline_typed_value(id, value)) {
                write_typed(id, *parsed);
                return;
            }
        }
    }
    write_raw(normalized, std::move(value));
}

void ComputedStyle::merge_missing(const Entries& defaults) {
    const Entries source = defaults;
    for (const auto& [name, value] : source) {
        if (!contains_normalized(name)) {
            set_normalized(name, value);
        }
    }
}

} // namespace tessera::ui::style
