// SPDX-License-Identifier: MIT
//
// Serialization of typed values to CSS text and semantic comparison across typed tables (ADR-085
// slices 7e/7f): the value-to-text side split out of `computed_value.cpp`.

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/foundation/value/typed_semantics.hpp"
#include "tessera/foundation/value/typed_tables.hpp"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {
namespace {

std::string format_float(float value) {
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    return std::string(buffer, result.ptr);
}

std::string scalar_text_impl(const ComputedValue& value) {
    const std::string number = value.tag == ValueTag::Integer
                                   ? std::to_string(static_cast<std::int32_t>(value.payload))
                                   : format_float(value.as_float());
    switch (value.tag) {
    case ValueTag::Integer:
        return number;
    case ValueTag::Number:
        return number;
    case ValueTag::Length:
        return number + std::string(unit_suffix(value.unit));
    case ValueTag::Percent:
        return number + "%";
    case ValueTag::Time:
        return number + (value.unit == Unit::Millis ? "ms" : "s");
    case ValueTag::Angle:
        return number + "deg";
    default:
        return {};
    }
}
} // namespace

// A typed keyword, colour or aggregate payload is an index into the table of the sheet that parsed
// it. Inheriting one into a style computed against a different sheet (or with no sheet table)
// therefore rebases it onto the process-wide inline tables: the value is copied, not reparsed, and
// no stale index can name a different entry in the child's table.
ComputedValue rebase_typed_value(ComputedValue value, const TypedTables* source,
                                 const TypedTables* destination) {
    if (source == nullptr || source == destination) {
        return value;
    }
    switch (value.tag) {
    case ValueTag::Keyword: {
        ComputedValue inline_value = inline_keyword_value(source->keywords.text(value.payload));
        inline_value.id = value.id;
        return inline_value;
    }
    case ValueTag::Color: {
        ComputedValue inline_value = inline_color_value(source->colors.at(value.payload));
        inline_value.id = value.id;
        inline_value.unit = value.unit;
        return inline_value;
    }
    case ValueTag::Ref: {
        const AggregateTable::Entry& entry = source->aggregates.at(value.payload);
        ComputedValue inline_value;
        inline_value.id = value.id;
        inline_value.tag = ValueTag::InlineRef;
        inline_value.payload =
            inline_typed_tables().aggregates.intern(entry.kind, entry.text, entry.value);
        return inline_value;
    }
    default:
        return value;
    }
}

std::string_view unit_suffix(Unit unit) noexcept {
    switch (unit) {
    case Unit::Px:
        return "px";
    case Unit::Millis:
        return "ms";
    case Unit::Seconds:
        return "s";
    case Unit::Deg:
        return "deg";
    case Unit::Em:
        return "em";
    case Unit::Rem:
        return "rem";
    case Unit::Pt:
        return "pt";
    case Unit::Cqw:
        return "cqw";
    case Unit::Cqh:
        return "cqh";
    case Unit::Cqi:
        return "cqi";
    case Unit::Cqb:
        return "cqb";
    case Unit::Cqmin:
        return "cqmin";
    case Unit::Cqmax:
        return "cqmax";
    case Unit::Vw:
    case Unit::Svw:
    case Unit::Lvw:
    case Unit::Dvw:
        return unit == Unit::Svw   ? "svw"
               : unit == Unit::Lvw ? "lvw"
               : unit == Unit::Dvw ? "dvw"
                                   : "vw";
    case Unit::Vh:
    case Unit::Svh:
    case Unit::Lvh:
    case Unit::Dvh:
        return unit == Unit::Svh   ? "svh"
               : unit == Unit::Lvh ? "lvh"
               : unit == Unit::Dvh ? "dvh"
                                   : "vh";
    case Unit::Vmin:
    case Unit::Svmin:
    case Unit::Lvmin:
    case Unit::Dvmin:
        return unit == Unit::Svmin   ? "svmin"
               : unit == Unit::Lvmin ? "lvmin"
               : unit == Unit::Dvmin ? "dvmin"
                                     : "vmin";
    case Unit::Vmax:
    case Unit::Svmax:
    case Unit::Lvmax:
    case Unit::Dvmax:
        return unit == Unit::Svmax   ? "svmax"
               : unit == Unit::Lvmax ? "lvmax"
               : unit == Unit::Dvmax ? "dvmax"
                                     : "vmax";
    case Unit::None:
    case Unit::ModernColor:
        return {};
    }
    return {};
}

std::string scalar_value_text(const ComputedValue& value) {
    switch (value.tag) {
    case ValueTag::Number:
    case ValueTag::Integer:
    case ValueTag::Length:
    case ValueTag::Percent:
    case ValueTag::Time:
    case ValueTag::Angle:
        return scalar_text_impl(value);
    case ValueTag::None:
    case ValueTag::Keyword:
    case ValueTag::Color:
    case ValueTag::Ref:
    case ValueTag::Symbol:
    case ValueTag::InlineKeyword:
    case ValueTag::InlineColor:
    case ValueTag::InlineRef:
        return {};
    }
    return {};
}
std::string derived_value_text(const ComputedValue& value, const TypedTables* tables) {
    switch (value.tag) {
    case ValueTag::Keyword:
        return tables != nullptr ? std::string(tables->keywords.text(value.payload))
                                 : std::string{};
    case ValueTag::Color:
        return tables != nullptr ? format_color(tables->colors.at(value.payload)) : std::string{};
    case ValueTag::Ref:
        return tables != nullptr ? tables->aggregates.at(value.payload).text : std::string{};
    default:
        return value_to_text(value, tables != nullptr ? *tables : inline_typed_tables());
    }
}

// Semantic equality across two table spaces: a sheet keyword/colour/aggregate has a different
// index in the defaults' table or in the process-wide inline table, so compare what the payload
// means, not the raw bytes.
bool same_typed_semantics(const ComputedValue& left, const TypedTables* left_tables,
                          const ComputedValue& right, const TypedTables* right_tables) {
    const auto keyword = [](const ComputedValue& value,
                            const TypedTables* tables) -> std::string_view {
        if (value.tag == ValueTag::Keyword) {
            return tables != nullptr ? tables->keywords.text(value.payload) : std::string_view{};
        }
        if (value.tag == ValueTag::InlineKeyword) {
            return symbols().name(static_cast<Symbol>(value.payload));
        }
        return {};
    };
    const auto color = [](const ComputedValue& value,
                          const TypedTables* tables) -> std::optional<ColorRgba> {
        if (value.tag == ValueTag::Color && tables != nullptr) {
            return tables->colors.at(value.payload);
        }
        if (value.tag == ValueTag::InlineColor) {
            const ColorTable& colors = inline_typed_tables().colors;
            return value.payload < colors.size()
                       ? std::optional<ColorRgba>{colors.at(value.payload)}
                       : std::nullopt;
        }
        return std::nullopt;
    };
    const auto aggregate = [](const ComputedValue& value,
                              const TypedTables* tables) -> std::optional<std::string_view> {
        if (value.tag == ValueTag::Ref && tables != nullptr) {
            return std::string_view(tables->aggregates.at(value.payload).text);
        }
        if (value.tag == ValueTag::InlineRef) {
            const AggregateTable& aggregates = inline_typed_tables().aggregates;
            return value.payload < aggregates.size()
                       ? std::optional<std::string_view>{aggregates.at(value.payload).text}
                       : std::nullopt;
        }
        return std::nullopt;
    };
    const bool left_keyword = left.tag == ValueTag::Keyword || left.tag == ValueTag::InlineKeyword;
    const bool right_keyword =
        right.tag == ValueTag::Keyword || right.tag == ValueTag::InlineKeyword;
    if (left_keyword || right_keyword) {
        return left_keyword && right_keyword &&
               keyword(left, left_tables) == keyword(right, right_tables);
    }
    const bool left_color = left.tag == ValueTag::Color || left.tag == ValueTag::InlineColor;
    const bool right_color = right.tag == ValueTag::Color || right.tag == ValueTag::InlineColor;
    if (left_color || right_color) {
        if (!left_color || !right_color) {
            return false;
        }
        const auto a = color(left, left_tables);
        const auto b = color(right, right_tables);
        return a && b && a->r == b->r && a->g == b->g && a->b == b->b && a->a == b->a;
    }
    const bool left_ref = left.tag == ValueTag::Ref || left.tag == ValueTag::InlineRef;
    const bool right_ref = right.tag == ValueTag::Ref || right.tag == ValueTag::InlineRef;
    if (left_ref || right_ref) {
        if (!left_ref || !right_ref) {
            return false;
        }
        const auto a = aggregate(left, left_tables);
        const auto b = aggregate(right, right_tables);
        return a && b && *a == *b;
    }
    return left.tag == right.tag && left.unit == right.unit && left.payload == right.payload;
}

std::string value_to_text(const ComputedValue& value, const TypedTables& tables) {
    switch (value.tag) {
    case ValueTag::None:
        return {};
    case ValueTag::Keyword:
        return std::string(tables.keywords.text(value.payload));
    case ValueTag::InlineKeyword:
        return std::string(symbols().name(static_cast<Symbol>(value.payload)));
    case ValueTag::InlineColor:
        return format_color(inline_typed_tables().colors.at(value.payload));
    case ValueTag::InlineRef:
        return inline_typed_tables().aggregates.at(value.payload).text;
    case ValueTag::Number:
    case ValueTag::Integer:
    case ValueTag::Length:
    case ValueTag::Percent:
    case ValueTag::Time:
    case ValueTag::Angle:
        return scalar_text_impl(value);
    case ValueTag::Color:
        return format_color(tables.colors.at(value.payload));
    case ValueTag::Ref:
        return tables.aggregates.at(value.payload).text;
    case ValueTag::Symbol:
        return {};
    }
    return {};
}

std::string inline_value_text(const ComputedValue& value) {
    switch (value.tag) {
    case ValueTag::InlineKeyword:
        return std::string(symbols().name(static_cast<Symbol>(value.payload)));
    case ValueTag::InlineColor:
        return format_color(inline_typed_tables().colors.at(value.payload));
    case ValueTag::InlineRef:
        return inline_typed_tables().aggregates.at(value.payload).text;
    case ValueTag::Number:
    case ValueTag::Integer:
    case ValueTag::Length:
    case ValueTag::Percent:
    case ValueTag::Time:
    case ValueTag::Angle:
        return scalar_text_impl(value);
    case ValueTag::None:
    case ValueTag::Keyword:
    case ValueTag::Color:
    case ValueTag::Ref:
    case ValueTag::Symbol:
        return {};
    }
    return {};
}

} // namespace tessera::ui::style
