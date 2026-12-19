// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/typed_value.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

struct ColorRgba;
struct TypedTables;

// Self-contained inline value builders (ADR-085 slice 7b), defined beside `inline_typed_tables()`.
// `inline_keyword_value` lower-cases and interns the keyword as a symbol; `inline_color_value`
// interns the float RGBA entry into the inline colour table. Neither parses CSS text.
[[nodiscard]] ComputedValue inline_keyword_value(std::string_view keyword);

[[nodiscard]] ComputedValue inline_color_value(const ColorRgba& color);

// The CSS suffix for a length unit (`px`, `em`, `vw`, ...); empty for a unit that is not a length
// or has no suffix.
[[nodiscard]] std::string_view unit_suffix(Unit unit) noexcept;

// The CSS text of a table-free scalar value (px, %, number, integer, time, angle), or empty for a
// table-backed/absent value. Used by the inline setter to keep its text projection.
[[nodiscard]] std::string scalar_value_text(const ComputedValue& value);

// Prints a typed value back as CSS text, for the designer's `style.info`: the form
// `parse_typed_value` accepts, so `parse_typed_value(id, value_to_text(v, t), t) == v` for every
// kind but a colour, which prints as its 8-bit CSS spelling (the table keeps the exact floats).
[[nodiscard]] std::string value_to_text(const ComputedValue& value, const TypedTables& tables);

// The CSS text of a self-contained inline typed value (scalar or `Inline*` tag). Empty for the
// sheet-local tags, which have no meaning without their sheet tables. Computed on demand; no
// inline declaration stores it.
[[nodiscard]] std::string inline_value_text(const ComputedValue& value);

} // namespace tessera::ui::style
