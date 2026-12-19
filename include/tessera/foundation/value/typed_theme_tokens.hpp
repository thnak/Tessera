// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/typed_value.hpp"

#include <map>
#include <string>

namespace tessera::ui::style {

// One typed theme token (ADR-085 slice 6): parsed once when the active theme sheet is prepared,
// keyed by custom-property name. Its text is kept for the guard that a `var(--token)` actually
// resolved to this token (an author override can shadow it); `typed.id` is `PropertyId::Count`
// until it is attached to the property that consumes it.
struct TypedThemeToken {
    std::string text;
    ComputedValue typed{};
};
using TypedThemeTokens = std::map<std::string, TypedThemeToken>;

} // namespace tessera::ui::style
