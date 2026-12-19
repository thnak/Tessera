// SPDX-License-Identifier: MIT

#pragma once

#include <string_view>

namespace tessera::ui::style {

// CSS Scroll Snap 1 grammars (issue #1308): `scroll-snap-type`, `scroll-snap-align`,
// `scroll-snap-stop` and the `scroll-margin-*` / `scroll-padding-*` longhands. V1 validates and
// computes them (the cascade, `@supports` and the property status table all agree); all of them
// also drive the controller through `scroll_snap_style.cpp` (`scroll-snap-stop: always` caps the
// directional wheel/key settle; the insets also feed `scroll_into_view`).
[[nodiscard]] bool is_scroll_snap_property(std::string_view property) noexcept;

// `property` is a `scroll-margin-*` or `scroll-padding-*` longhand or either shorthand.
[[nodiscard]] bool is_scroll_inset_property(std::string_view property) noexcept;

// True when `value` (any case, trimmed) is valid for `property`. A `<length>` is a number with a
// unit, a percentage, or a bare 0; `calc()` and `var()` are not judged here. `scroll-padding`
// additionally takes `auto` and never a negative length.
[[nodiscard]] bool scroll_snap_value_valid(std::string_view property, std::string_view value);

// The diagnostic text for a rejected value of `property`.
[[nodiscard]] const char* scroll_snap_message(std::string_view property) noexcept;

} // namespace tessera::ui::style
