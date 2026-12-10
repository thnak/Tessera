// SPDX-License-Identifier: MIT

#pragma once

#include <string_view>

namespace tessera::ui::style {

// The font properties of CSS Fonts 4 that the one committed face cannot act on (issue #1310):
// `font-optical-sizing`, `font-size-adjust`, `font-stretch`, `font-synthesis` and
// `font-variation-settings` are validated and computed only, like `font-family`; `font-kerning` is
// applied (`none` switches the `kern` feature off, `normal` on). One grammar serves the declaration
// validator and `@supports`.
[[nodiscard]] bool is_font_misc_property(std::string_view property) noexcept;

// True when `value` (any case, trimmed) is valid for `property`. `var()` and the CSS-wide keywords
// are judged by the caller.
[[nodiscard]] bool font_misc_value_valid(std::string_view property, std::string_view value);

// The diagnostic text for a rejected value of `property`.
[[nodiscard]] const char* font_misc_message(std::string_view property) noexcept;

} // namespace tessera::ui::style
