// SPDX-License-Identifier: MIT
//
// The computed-value half of `@property`: the registration a custom property name resolves to, and
// the canonical form its registered syntax computes to. Kept out of `var_resolve.cpp` so the typed
// path stays a small, directly tested unit.

#pragma once

#include "tessera/ui/style/var/property_registration.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::style::detail {

// The effective registration of `name`, or null. A later registration of the same name wins (a
// sheet that re-registers a property updates it), so the vector is scanned from the end.
[[nodiscard]] const PropertyRegistration*
find_property_registration(const std::vector<PropertyRegistration>* registrations,
                           std::string_view name);

// The canonical computed value of `value` for `registration`, or nullopt when it does not match the
// registered syntax (the guaranteed-invalid value). A universal (`*`) registration returns the
// trimmed token stream unchanged: `*` promises no typing, so neither validates nor rewrites.
[[nodiscard]] std::optional<std::string>
canonical_registered_value(const PropertyRegistration& registration, std::string_view value);

} // namespace tessera::ui::style::detail
