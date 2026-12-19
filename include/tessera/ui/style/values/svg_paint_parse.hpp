// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/svg_paint_values.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

// True for the four registered SVG paint longhands.
[[nodiscard]] bool is_svg_paint_property(std::string_view property) noexcept;

// `fill` / `stroke`: a colour (named, hex, rgb()/hsl(), colour functions), `none`, `currentColor`
// or a CSS-wide keyword.
[[nodiscard]] bool is_svg_paint_color(std::string_view text);

// Validates a declaration value for one of the four properties (after `var()` has been ruled out
// by the caller); the CSS-wide keywords are always accepted.
[[nodiscard]] bool svg_paint_value_valid(std::string_view property, std::string_view value);

// Diagnostic text for a rejected value, naming the accepted grammar.
[[nodiscard]] const char* svg_paint_value_message(std::string_view property) noexcept;

} // namespace tessera::ui::style
