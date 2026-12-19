// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/core/property_id.hpp"
#include "tessera/ui/style/core/typed_value.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

// Parsing and printing of typed values (ADR-085). Needs only the eight-byte `ComputedValue`; the
// tables the parsers fill are named by reference, so a caller that passes one includes
// `typed_tables.hpp` itself.
struct ColorRgba;
struct TypedTables;

// Self-contained inline value builders (ADR-085 slice 7b), defined beside `inline_typed_tables()`.
// `inline_keyword_value` lower-cases and interns the keyword as a symbol; `inline_color_value`
// interns the float RGBA entry into the inline colour table. Neither parses CSS text.
[[nodiscard]] ComputedValue inline_keyword_value(std::string_view keyword);
[[nodiscard]] ComputedValue inline_color_value(const ColorRgba& color);

// Parses `text` as the value of `property` when it is one of the scalar forms: a keyword, a
// number, a px length (a unitless zero is a length where the property takes one), a percentage, a
// time, an angle or a colour. Returns nullopt for everything else - aggregates, lists, `var()`,
// `calc()`, a relative unit - which still need the hole structure and aggregate tables of the
// following slices. A colour is tried for the properties whose name is `color` or ends in
// `-color`; every other bare identifier is a keyword.
[[nodiscard]] std::optional<ComputedValue>
parse_typed_value(PropertyId property, std::string_view text, TypedTables& tables);

// The CSS suffix for a length unit (`px`, `em`, `vw`, ...); empty for a unit that is not a length
// or has no suffix.
[[nodiscard]] std::string_view unit_suffix(Unit unit) noexcept;

// Parses one `<length>` token (a number with a length unit, or a bare number) into a
// `ValueTag::Length` or `ValueTag::Number` `ComputedValue` with no property id. Used by the
// aggregate parsers (border-spacing) that hold a length without a single property.
[[nodiscard]] std::optional<ComputedValue> parse_length_component(std::string_view text,
                                                                  bool count = true);

// Parses `text` into a self-contained inline typed value (ADR-085 slice 7b): scalars keep their
// direct payloads and keywords, colours and aggregates carry `Inline*` tags indexing
// `inline_typed_tables()`. Returns nullopt for holes, relative units, open-ended values and
// invalid text, which stay on the raw text fallback. Counts one parse of the value's kind.
[[nodiscard]] std::optional<ComputedValue> parse_inline_typed_value(PropertyId property,
                                                                    std::string_view text);

// Parses a theme token's text without a target property (ADR-085 slice 6). It recognises the
// scalar forms plus a colour (tried before a bare keyword) and interns table entries into
// `tables`; lists, aggregates, holes and relative units return nullopt and keep the text path.
// The result's id is `PropertyId::Count`; the resolver sets it to the property it feeds.
[[nodiscard]] std::optional<ComputedValue> parse_typed_token_value(std::string_view text,
                                                                   TypedTables& tables);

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
