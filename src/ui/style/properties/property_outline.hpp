// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/properties/property_registry.hpp"

// The `outline` shorthand the property registry delegates (issue #1311).
namespace tessera::ui::style {

// `outline: <outline-width> || <outline-style> || <outline-color>`. Always emits the three
// longhands, so an omitted component resets to its initial value (`medium`, `none`,
// `currentColor`), as the CSS shorthand does: `outline: 2px` therefore paints nothing, exactly as
// in a browser. `outline-offset` is not part of the shorthand and is left alone. A repeated or
// unknown component drops the whole declaration with a diagnostic instead of applying half of it.
[[nodiscard]] PropertyExpansionResult expand_outline_shorthand(const Declaration& declaration);

} // namespace tessera::ui::style
