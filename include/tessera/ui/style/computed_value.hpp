// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/aggregate_values.hpp"
#include "tessera/ui/style/color.hpp"
#include "tessera/ui/style/property_id.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace tessera::ui::style {

// What a typed value holds (ADR-085 section 2). `Ref` is an index into the immutable aggregate
// table (background/mask layers, shadows, filters and transforms; slice 5).
enum class ValueTag : std::uint8_t {
    None,    // no value (an absent declaration)
    Keyword, // payload: an index into `TypedTables::keywords`
    Number,  // payload: f32 bits
    Integer, // payload: int32 bits
    Length,  // payload: f32 bits, in `unit` (px is the only length unit after resolution)
    Percent, // payload: f32 bits, 0 to 100 scale as written
    Color,   // payload: an index into `TypedTables::colors` (always a float RGBA entry)
    Time,    // payload: f32 bits, in `unit` (s or ms, as written)
    Angle,   // payload: f32 bits, in `unit` (deg)
    Symbol,  // payload: an ADR-086 symbol
    Ref,     // payload: an index into an aggregate table
};

enum class Unit : std::uint8_t { None, Px, Deg, Seconds, Millis };

// One declared value, eight bytes. The payload's meaning follows `tag`.
struct ComputedValue {
    PropertyId id = PropertyId::Count;
    ValueTag tag = ValueTag::None;
    Unit unit = Unit::None;
    std::uint32_t payload = 0;

    [[nodiscard]] float as_float() const noexcept;
    bool operator==(const ComputedValue&) const = default;

    // Self-contained scalar constructors for generated inline style setters (ADR-085 slice 6):
    // their payload carries the value directly, so no sheet table is needed. Table-backed kinds
    // (keyword, colour, aggregate) are parsed at the call site by the string setter instead.
    [[nodiscard]] static constexpr ComputedValue px(float value) noexcept {
        return length(value, Unit::Px);
    }
    [[nodiscard]] static constexpr ComputedValue percent(float value) noexcept {
        return scalar(ValueTag::Percent, Unit::None, value);
    }
    [[nodiscard]] static constexpr ComputedValue number(float value) noexcept {
        return scalar(ValueTag::Number, Unit::None, value);
    }
    [[nodiscard]] static constexpr ComputedValue integer(std::int32_t value) noexcept {
        ComputedValue out;
        out.tag = ValueTag::Integer;
        out.payload = static_cast<std::uint32_t>(value);
        return out;
    }
    [[nodiscard]] static constexpr ComputedValue seconds(float value) noexcept {
        return scalar(ValueTag::Time, Unit::Seconds, value);
    }
    [[nodiscard]] static constexpr ComputedValue millis(float value) noexcept {
        return scalar(ValueTag::Time, Unit::Millis, value);
    }
    [[nodiscard]] static constexpr ComputedValue deg(float value) noexcept {
        return scalar(ValueTag::Angle, Unit::Deg, value);
    }

private:
    [[nodiscard]] static constexpr ComputedValue scalar(ValueTag kind, Unit unit_value,
                                                        float value) noexcept {
        ComputedValue out;
        out.tag = kind;
        out.unit = unit_value;
        out.payload = std::bit_cast<std::uint32_t>(value);
        return out;
    }
    [[nodiscard]] static constexpr ComputedValue length(float value, Unit unit_value) noexcept {
        return scalar(ValueTag::Length, unit_value, value);
    }
};

static_assert(sizeof(ComputedValue) == 8, "a typed value is eight bytes (ADR-085)");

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
    std::vector<std::string> keywords_;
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
    std::vector<ColorRgba> colors_;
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
    std::vector<Entry> entries_;
    std::unordered_map<std::string, std::uint32_t> index_;
};

// The tables typed values index into; they travel with the prepared stylesheet.
struct TypedTables {
    KeywordTable keywords;
    ColorTable colors;
    AggregateTable aggregates;
};

// Parses `text` as the value of `property` when it is one of the scalar forms: a keyword, a
// number, a px length (a unitless zero is a length where the property takes one), a percentage, a
// time, an angle or a colour. Returns nullopt for everything else - aggregates, lists, `var()`,
// `calc()`, a relative unit - which still need the hole structure and aggregate tables of the
// following slices. A colour is tried for the properties whose name is `color` or ends in
// `-color`; every other bare identifier is a keyword.
[[nodiscard]] std::optional<ComputedValue>
parse_typed_value(PropertyId property, std::string_view text, TypedTables& tables);

// Parses a theme token's text without a target property (ADR-085 slice 6). It recognises the
// scalar forms plus a colour (tried before a bare keyword) and interns table entries into
// `tables`; lists, aggregates, holes and relative units return nullopt and keep the text path.
// The result's id is `PropertyId::Count`; the resolver sets it to the property it feeds.
[[nodiscard]] std::optional<ComputedValue> parse_typed_token_value(std::string_view text,
                                                                   TypedTables& tables);

// The CSS text of a table-free scalar value (`px`, `%`, number, integer, time, angle), or empty
// for a table-backed/absent value. Used by the inline setter to keep its text projection.
[[nodiscard]] std::string scalar_value_text(const ComputedValue& value);

// Prints a typed value back as CSS text, for the designer's `style.info`: the form
// `parse_typed_value` accepts, so `parse_typed_value(id, value_to_text(v, t), t) == v` for every
// kind but a colour, which prints as its 8-bit CSS spelling (the table keeps the exact floats).
[[nodiscard]] std::string value_to_text(const ComputedValue& value, const TypedTables& tables);

} // namespace tessera::ui::style
