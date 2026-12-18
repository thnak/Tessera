// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/aggregate_values.hpp"
#include "tessera/ui/style/color.hpp"
#include "tessera/ui/style/property_id.hpp"
#include "tessera/ui/style/typed_value.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace tessera::ui::style {

// Interned keywords. One shared space for every property (owner decision, ADR-085): a keyword is
// stored lower case, so `Auto` and `auto` are one entry, and a value compares by index.
class KeywordTable {
public:
    [[nodiscard]] std::uint32_t intern(std::string_view keyword);
    [[nodiscard]] std::string_view text(std::uint32_t index) const;
    [[nodiscard]] std::size_t size() const noexcept {
        return keywords_.size();
    }

private:
    // `std::deque` keeps every returned text view valid when the table grows: the inline tables
    // (slice 7b) are append-only and process-wide, so a reader may hold a view across interning.
    std::deque<std::string> keywords_;
    std::unordered_map<std::string, std::uint32_t> index_;
};

// Colours are always a float RGBA entry (owner decision, ADR-085), deduplicated by exact bits so a
// colour never changes on its way through the table.
class ColorTable {
public:
    [[nodiscard]] std::uint32_t intern(const ColorRgba& color);
    [[nodiscard]] const ColorRgba& at(std::uint32_t index) const;
    [[nodiscard]] std::size_t size() const noexcept {
        return colors_.size();
    }

private:
    std::deque<ColorRgba> colors_;
    std::unordered_map<std::string, std::uint32_t> index_;
};

// Parsed aggregate values (ADR-085 slice 5), deduplicated by kind and trimmed text so the table
// order is deterministic and equal declarations share one index. The text is kept for
// `value_to_text` and for the text-keyed consumer caches; the parsed value is what steady-frame
// consumers read.
class AggregateTable {
public:
    struct Entry {
        AggregateKind kind = AggregateKind::None;
        std::string text;
        AggregateValue value;
    };

    [[nodiscard]] std::uint32_t intern(AggregateKind kind, std::string_view text,
                                       AggregateValue value);
    [[nodiscard]] std::optional<std::uint32_t>
    parse_and_intern(AggregateKind kind, std::string_view text, bool count = true);
    [[nodiscard]] const Entry& at(std::uint32_t index) const;
    [[nodiscard]] std::size_t size() const noexcept {
        return entries_.size();
    }
    [[nodiscard]] bool equals(const AggregateTable& other) const;

private:
    // Deque: an inline aggregate pointer stays valid when the process-wide table grows (slice 7b).
    std::deque<Entry> entries_;
    std::unordered_map<std::string, std::uint32_t> index_;
};

// The tables typed values index into; they travel with the prepared stylesheet.
struct TypedTables {
    KeywordTable keywords;
    ColorTable colors;
    AggregateTable aggregates;
};

// The process-wide append-only tables that inline typed values index (ADR-085 slice 7b). A node's
// inline declaration has no sheet handle, so a colour or aggregate value parsed by an inline
// setter indexes this table instead of `PreparedStyleSheet`'s local one; an inline keyword is an
// ADR-086 `Symbol` (carried directly in the payload). UI thread only: like every style mutation,
// interning happens on the thread that owns the scene; the table is never destroyed so a style
// read after a static teardown stays valid. Append-only: distinct inline values accumulate for the
// process lifetime. Defined in `tessera_scene` (`inline_value_tables.cpp`), which both the scene
// and the style library link.
[[nodiscard]] TypedTables& inline_typed_tables();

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
