// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/typed_value.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

// Installs the colour, aggregate and clip-path text parsers behind the boundary readers of
// `value_codec.hpp`. Every entry point below installs them on first use; a program that hands raw
// text to a reader without going through one of them (a test of a reader's text path) calls this
// itself.
void install_text_parsers() noexcept;

namespace detail {
void ensure_text_parsers_installed() noexcept;
} // namespace detail

// Parsing and printing of typed values (ADR-085). Needs only the eight-byte `ComputedValue`; the
// tables the parsers fill are named by reference, so a caller that passes one includes
// `typed_tables.hpp` itself.
struct ColorRgba;
struct TypedTables;

// Parses `text` as the value of `property` when it is one of the scalar forms: a keyword, a
// number, a px length (a unitless zero is a length where the property takes one), a percentage, a
// time, an angle or a colour. Returns nullopt for everything else - aggregates, lists, `var()`,
// `calc()`, a relative unit - which still need the hole structure and aggregate tables of the
// following slices. A colour is tried for the properties whose name is `color` or ends in
// `-color`; every other bare identifier is a keyword.
[[nodiscard]] std::optional<ComputedValue>
parse_typed_value(PropertyId property, std::string_view text, TypedTables& tables);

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

} // namespace tessera::ui::style
