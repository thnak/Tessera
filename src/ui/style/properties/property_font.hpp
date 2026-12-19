// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/properties/property_registry.hpp"

// The `font` shorthand the property registry delegates (issue #1883).
namespace tessera::ui::style {

// `font: [<font-style> || <font-weight>]? <font-size> [/ <line-height>]? <font-family>`. Always
// emits font-style, font-weight, font-size, line-height and font-family, so an omitted component
// resets to its initial value (`normal`, `400`, `normal`), as the CSS shorthand does. A CSS-wide
// keyword reaches all five longhands. The system-font keywords (`caption`, `menu`, ...), the
// `small-caps` variant and the font-stretch keywords are valid CSS but are not modelled by V1
// inside the shorthand: they drop the whole declaration with an UnsupportedValue diagnostic that
// names the longhand to write instead, never a guess. A malformed value is an InvalidShorthand.
[[nodiscard]] PropertyExpansionResult expand_font_shorthand(const Declaration& declaration);

} // namespace tessera::ui::style
