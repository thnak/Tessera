// SPDX-License-Identifier: MIT

#pragma once

#include <string_view>

namespace tessera::ui::style {

// The CSS UI / Images / Will Change / anchor-position properties of issue #1311: the `outline`
// family, `caret-color`, `accent-color`, `scrollbar-width`, `scrollbar-color`, `will-change`,
// `resize`, `appearance`, `object-fit`, `object-position`, `touch-action`, `anchor-name` and
// `position-anchor`, plus `layout-animation` (ADR-139). One validator so the declaration check and
// `@supports` agree. Which of them the engine reads is in stylesheet-property-status-v1.md.
[[nodiscard]] bool is_ui_misc_property(std::string_view property) noexcept;

// True when `value` (any case, trimmed) is valid for `property`; the `outline` shorthand is judged
// by whether it expands.
[[nodiscard]] bool ui_misc_value_valid(std::string_view property, std::string_view value);

// The diagnostic text for a rejected value of `property`.
[[nodiscard]] const char* ui_misc_message(std::string_view property) noexcept;

} // namespace tessera::ui::style
