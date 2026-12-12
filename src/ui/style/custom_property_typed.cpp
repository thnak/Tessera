// SPDX-License-Identifier: MIT

#include "custom_property_typed.hpp"
#include "property_syntax.hpp"
#include "tessera/detail/text_util.hpp"

#include <string>
#include <string_view>

namespace tessera::ui::style::detail {

const PropertyRegistration*
find_property_registration(const std::vector<PropertyRegistration>* registrations,
                           std::string_view name) {
    if (registrations == nullptr || registrations->empty()) {
        return nullptr;
    }
    for (auto it = registrations->rbegin(); it != registrations->rend(); ++it) {
        if (it->name == name) {
            return &*it;
        }
    }
    return nullptr;
}

std::optional<std::string> canonical_registered_value(const PropertyRegistration& registration,
                                                      std::string_view value) {
    if (registration.universal) {
        return std::string(tessera::detail::trim(value));
    }
    PropertySyntax syntax;
    if (!parse_property_syntax(registration.syntax, syntax)) {
        // The registration was validated when it was parsed; an unparsable syntax here can only
        // come from a hand-built registration, which is treated as untyped rather than invalid.
        return std::string(tessera::detail::trim(value));
    }
    return canonical_property_value(syntax, value);
}

} // namespace tessera::ui::style::detail
