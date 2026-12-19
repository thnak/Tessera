// SPDX-License-Identifier: MIT
//
// The registry's initial values, shared by every computed style it computes (issue #735, slices E
// and F; ADR-085 slice 7d). See the header for why the table exists; this file builds the typed
// initials from the canonical property table and answers the id-indexed reads.

#include "tessera/ui/style/core/property_id.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/style_defaults.hpp"
#include "tessera/ui/style/values/typed_tables.hpp"
#include "values/typed_parse_internal.hpp"

#include <cstddef>
#include <memory>
#include <string_view>

namespace tessera::ui::style {

StyleDefaults::StyleDefaults()
    : typed_tables_(std::make_unique<TypedTables>()) {
    for (std::size_t i = 0; i < kPropertyCount; ++i) {
        const std::string_view initial(kPropertyTable[i].initial);
        if (initial.empty()) {
            continue;
        }
        const PropertyId property = static_cast<PropertyId>(i);
        if (const auto typed =
                detail::parse_typed_default_value(property, initial, *typed_tables_)) {
            typed_initials_[i] = *typed;
        }
    }
}

StyleDefaults::~StyleDefaults() = default;

std::uint16_t StyleDefaults::id(std::string_view name) const {
    const PropertyId property = property_id(name);
    return property == PropertyId::Count ? kNoId : static_cast<std::uint16_t>(property);
}

std::string_view StyleDefaults::name_of(std::uint16_t id) const {
    return static_cast<std::size_t>(id) < kPropertyCount
               ? property_name(static_cast<PropertyId>(id))
               : std::string_view{};
}

StyleValue StyleDefaults::initial_of(std::uint16_t id) const {
    if (static_cast<std::size_t>(id) >= kPropertyCount) {
        return nullptr;
    }
    // An empty initial value means "absent until declared", not "the empty string": the animation
    // and transition names must not appear in a computed style until a rule sets them.
    const std::string_view initial(kPropertyTable[id].initial);
    return initial.empty() ? StyleValue{} : StyleValue(initial);
}

const ComputedValue* StyleDefaults::typed_initial_of(std::uint16_t id) const noexcept {
    if (static_cast<std::size_t>(id) >= kPropertyCount ||
        typed_initials_[id].tag == ValueTag::None) {
        return nullptr;
    }
    return &typed_initials_[id];
}

StyleValue StyleDefaults::find(std::string_view name) const {
    return initial_of(id(name));
}

void PropertyRegistry::build_defaults() {
    defaults_ = std::make_shared<const StyleDefaults>();
}

} // namespace tessera::ui::style
