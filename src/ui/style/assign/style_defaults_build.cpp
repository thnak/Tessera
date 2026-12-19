// SPDX-License-Identifier: MIT
//
// The one constructor of the registry's initial-value table: it parses every property's initial
// text into its typed form. The table and its readers are in the `computed` area (a reader never
// builds one); only the property registry does, so the parser dependency is here and not in every
// reader.

#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/style/computed/style_defaults.hpp"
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

} // namespace tessera::ui::style
