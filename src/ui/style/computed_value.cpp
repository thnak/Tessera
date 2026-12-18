// SPDX-License-Identifier: MIT

#include "color_names.hpp"
#include "tessera/ui/style/computed_value.hpp"
#include "tessera/ui/style/parse_counters.hpp"
#include "tessera/ui/style/symbol.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstring>
#include <system_error>

namespace tessera::ui::style {
namespace {

std::uint32_t float_bits(float value) noexcept {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

bool is_identifier(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    const auto start = static_cast<unsigned char>(text.front());
    if (std::isalpha(start) == 0 && text.front() != '-') {
        return false;
    }
    if (text.size() >= 2 && text[0] == '-' && text[1] == '-') {
        return false; // a custom property reference is a symbol, not a keyword
    }
    return std::all_of(text.begin(), text.end(), [](unsigned char c) {
        return std::isalnum(c) != 0 || c == '-' || c == '_';
    });
}

bool is_color_property(PropertyId property) {
    const std::string_view name = property_name(property);
    return name == "color" || name == "fill" || name == "stroke" ||
           (name.size() > 6 && name.substr(name.size() - 6) == "-color");
}

// True when a colour property value cannot be converted yet because it needs the element's
// context: a `var()` reference (substituted later) or a `from currentColor` relative origin
// (the element's own `color`). `light-dark()`/`color-mix()` and a relative colour with a
// concrete origin are context-free colours and were always converted here; deferring those
// would drop them from the typed table. On a deferred value this function returns nullopt,
// which the cascade reads as a hole and re-resolves after substitution.
bool holds_deferred_color_call(std::string_view lowered) {
    return lowered.find("var(") != std::string_view::npos ||
           lowered.find("(from currentcolor") != std::string_view::npos ||
           lowered.find("env(") != std::string_view::npos;
}

// The CSS-wide keywords keep their keyword meaning on a colour property (a `color: inherit`
// inherits, it does not become a colour named inherit), and `currentcolor` stays the keyword
// the paint pass resolves. Everything else that parses as a colour converts.
bool is_css_wide_keyword(std::string_view lowered) {
    return lowered == "inherit" || lowered == "initial" || lowered == "unset" ||
           lowered == "revert" || lowered == "revert-layer" || lowered == "currentcolor";
}

// A number as CSS writes it: optional sign, digits, optional fraction. No exponent, so a unit
// suffix such as `em` is never read as one.
bool split_number(std::string_view text, float& value, std::string_view& suffix) {
    std::size_t end = 0;
    if (end < text.size() && (text[end] == '+' || text[end] == '-')) {
        ++end;
    }
    const std::size_t digits_start = end;
    while (end < text.size() && std::isdigit(static_cast<unsigned char>(text[end])) != 0) {
        ++end;
    }
    if (end < text.size() && text[end] == '.') {
        ++end;
        while (end < text.size() && std::isdigit(static_cast<unsigned char>(text[end])) != 0) {
            ++end;
        }
    }
    if (end == digits_start || (end == digits_start + 1 && text[digits_start] == '.')) {
        return false;
    }
    std::string_view number = text.substr(0, end);
    if (number.front() == '+') {
        number.remove_prefix(1);
    }
    const auto result = std::from_chars(number.data(), number.data() + number.size(), value);
    if (result.ec != std::errc{} || result.ptr != number.data() + number.size() ||
        !std::isfinite(value)) {
        return false;
    }
    suffix = text.substr(end);
    return true;
}

std::string format_float(float value) {
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    return std::string(buffer, result.ptr);
}

} // namespace

float ComputedValue::as_float() const noexcept {
    float value = 0.0f;
    std::memcpy(&value, &payload, sizeof(value));
    return value;
}

std::uint32_t KeywordTable::intern(std::string_view keyword) {
    std::string key = lower(keyword);
    const auto found = index_.find(key);
    if (found != index_.end()) {
        return found->second;
    }
    const auto index = static_cast<std::uint32_t>(keywords_.size());
    keywords_.push_back(key);
    index_.emplace(std::move(key), index);
    return index;
}

std::string_view KeywordTable::text(std::uint32_t index) const {
    return index < keywords_.size() ? std::string_view(keywords_[index]) : std::string_view{};
}

namespace {

std::optional<ComputedValue> parse_typed_value_impl(PropertyId property, std::string_view text,
                                                    TypedTables& tables, bool count,
                                                    bool inline_values) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    if (property == PropertyId::Count || text.empty()) {
        return std::nullopt;
    }
    ComputedValue value;
    value.id = property;

    // Aggregate families (ADR-085 slice 5) parse once into the shared aggregate table; `none` and
    // the CSS-wide keywords stay keywords, and a hole falls through to the raw text fallback.
    if (const AggregateKind kind = aggregate_kind_for(property); kind != AggregateKind::None) {
        const std::string lowered = lower(text);
        if (!is_css_wide_keyword(lowered) && lowered != "none") {
            if (const auto index = tables.aggregates.parse_and_intern(kind, text, count)) {
                value.tag = inline_values ? ValueTag::InlineRef : ValueTag::Ref;
                value.payload = *index;
                return value;
            }
        }
    }

    float number = 0.0f;
    std::string_view suffix;
    if (split_number(text, number, suffix)) {
        const std::string unit = lower(suffix);
        value.payload = float_bits(number);
        if (unit.empty()) {
            value.tag = ValueTag::Number;
            if (count) {
                count_parse(ParseKind::Number);
            }
        } else if (unit == "px") {
            value.tag = ValueTag::Length;
            value.unit = Unit::Px;
            if (count) {
                count_parse(ParseKind::Length);
            }
        } else if (unit == "%") {
            value.tag = ValueTag::Percent;
            if (count) {
                count_parse(ParseKind::Number);
            }
        } else if (unit == "s") {
            value.tag = ValueTag::Time;
            value.unit = Unit::Seconds;
            if (count) {
                count_parse(ParseKind::Time);
            }
        } else if (unit == "ms") {
            value.tag = ValueTag::Time;
            value.unit = Unit::Millis;
            if (count) {
                count_parse(ParseKind::Time);
            }
        } else if (unit == "deg") {
            value.tag = ValueTag::Angle;
            value.unit = Unit::Deg;
        } else {
            return std::nullopt; // a relative unit is a hole
        }
        return value;
    }
    if (is_color_property(property)) {
        const std::string lowered = lower(text);
        if (!is_css_wide_keyword(lowered) && !holds_deferred_color_call(lowered)) {
            const ColorParseResult color = parse_color(text);
            if (color.ok) {
                value.tag = inline_values ? ValueTag::InlineColor : ValueTag::Color;
                value.payload = tables.colors.intern(color.color);
                return value;
            }
            return std::nullopt;
        }
    }
    if (is_identifier(text)) {
        if (inline_values) {
            value.tag = ValueTag::InlineKeyword;
            value.payload = static_cast<std::uint32_t>(symbols().intern(lower(text)));
        } else {
            value.tag = ValueTag::Keyword;
            value.payload = tables.keywords.intern(text);
        }
        return value;
    }
    return std::nullopt;
}

} // namespace

std::optional<ComputedValue> parse_typed_value(PropertyId property, std::string_view text,
                                               TypedTables& tables) {
    return parse_typed_value_impl(property, text, tables, true, false);
}

std::optional<ComputedValue> parse_inline_typed_value(PropertyId property, std::string_view text) {
    return parse_typed_value_impl(property, text, inline_typed_tables(), true, true);
}

std::optional<ComputedValue> parse_typed_token_value(std::string_view text, TypedTables& tables) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    if (text.empty()) {
        return std::nullopt;
    }
    const std::string lowered = lower(text);
    if (lowered.find("var(") != std::string::npos || lowered.find("calc(") != std::string::npos ||
        lowered.find("env(") != std::string::npos ||
        lowered.find("light-dark(") != std::string::npos) {
        // `light-dark()` depends on the element's color-scheme, so it is resolved in the cascade
        // rather than typed against the default light context here.
        return std::nullopt;
    }
    ComputedValue value;
    value.id = PropertyId::Count;
    float number = 0.0f;
    std::string_view suffix;
    if (split_number(text, number, suffix)) {
        const std::string unit = lower(suffix);
        value.payload = float_bits(number);
        if (unit.empty()) {
            value.tag = ValueTag::Number;
            count_parse(ParseKind::Number);
        } else if (unit == "px") {
            value.tag = ValueTag::Length;
            value.unit = Unit::Px;
            count_parse(ParseKind::Length);
        } else if (unit == "%") {
            value.tag = ValueTag::Percent;
            count_parse(ParseKind::Number);
        } else if (unit == "s") {
            value.tag = ValueTag::Time;
            value.unit = Unit::Seconds;
            count_parse(ParseKind::Time);
        } else if (unit == "ms") {
            value.tag = ValueTag::Time;
            value.unit = Unit::Millis;
            count_parse(ParseKind::Time);
        } else if (unit == "deg") {
            value.tag = ValueTag::Angle;
            value.unit = Unit::Deg;
        } else {
            return std::nullopt;
        }
        return value;
    }
    bool color_candidate =
        text.front() == '#' || text.find('(') != std::string_view::npos || lowered == "transparent";
    if (!color_candidate && is_identifier(text)) {
        const auto& named = detail::named_colors();
        color_candidate = named.find(lowered) != named.end();
    }
    if (color_candidate && !is_css_wide_keyword(lowered) && !holds_deferred_color_call(lowered)) {
        const ColorParseResult color = parse_color(text);
        if (color.ok) {
            value.tag = ValueTag::Color;
            value.payload = tables.colors.intern(color.color);
            return value;
        }
    }
    if (is_identifier(text)) {
        value.tag = ValueTag::Keyword;
        value.payload = tables.keywords.intern(text);
        return value;
    }
    return std::nullopt;
}

std::string scalar_value_text(const ComputedValue& value) {
    switch (value.tag) {
    case ValueTag::None:
    case ValueTag::Keyword:
    case ValueTag::Color:
    case ValueTag::Ref:
    case ValueTag::Symbol:
    case ValueTag::InlineKeyword:
    case ValueTag::InlineColor:
    case ValueTag::InlineRef:
        return {};
    case ValueTag::Number:
        return format_float(value.as_float());
    case ValueTag::Integer:
        return std::to_string(static_cast<std::int32_t>(value.payload));
    case ValueTag::Length:
        return format_float(value.as_float()) + "px";
    case ValueTag::Percent:
        return format_float(value.as_float()) + "%";
    case ValueTag::Time:
        return format_float(value.as_float()) + (value.unit == Unit::Millis ? "ms" : "s");
    case ValueTag::Angle:
        return format_float(value.as_float()) + "deg";
    }
    return {};
}

namespace detail {

std::optional<ComputedValue> parse_typed_default_value(PropertyId property, std::string_view text,
                                                       TypedTables& tables) {
    return parse_typed_value_impl(property, text, tables, false, false);
}

} // namespace detail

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
        return format_float(value.as_float());
    case ValueTag::Integer:
        return std::to_string(static_cast<std::int32_t>(value.payload));
    case ValueTag::Length:
        return format_float(value.as_float()) + "px";
    case ValueTag::Percent:
        return format_float(value.as_float()) + "%";
    case ValueTag::Time:
        return format_float(value.as_float()) + (value.unit == Unit::Millis ? "ms" : "s");
    case ValueTag::Angle:
        return format_float(value.as_float()) + "deg";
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
        return scalar_value_text(value);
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
