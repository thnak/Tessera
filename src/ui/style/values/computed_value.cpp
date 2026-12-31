// SPDX-License-Identifier: MIT

#include "calc_fold.hpp"
#include "color/color_names.hpp"
#include "color/math_function.hpp"
#include "tessera/foundation/value/parse_counters.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/query/viewport_units.hpp"
#include "tessera/ui/style/values/aggregate_parse.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"
#include "typed_parse_internal.hpp"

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
    // `light-dark()` reads the element's color-scheme and a relative colour (`from currentColor`
    // or any other origin) reads the element's own `color`; both only resolve at computed-value
    // time (ADR-085 slice 7f), like `var()`/`env()`. Leaving their text raw lets the cascade
    // substitute and then type the result against the element's context.
    return lowered.find("var(") != std::string_view::npos ||
           lowered.find("(from currentcolor") != std::string_view::npos ||
           lowered.find("light-dark(") != std::string_view::npos ||
           lowered.find("color-mix(") != std::string_view::npos ||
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

std::string_view trim_view(std::string_view text) noexcept {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

Unit viewport_unit_for(ViewportSize size, ViewportAxis axis) noexcept {
    // Encoded once: the Unit enumerators above name each (family, axis) pair.
    switch (size) {
    case ViewportSize::Default:
        switch (axis) {
        case ViewportAxis::Width:
            return Unit::Vw;
        case ViewportAxis::Height:
            return Unit::Vh;
        case ViewportAxis::Min:
            return Unit::Vmin;
        case ViewportAxis::Max:
            return Unit::Vmax;
        }
        break;
    case ViewportSize::Small:
        switch (axis) {
        case ViewportAxis::Width:
            return Unit::Svw;
        case ViewportAxis::Height:
            return Unit::Svh;
        case ViewportAxis::Min:
            return Unit::Svmin;
        case ViewportAxis::Max:
            return Unit::Svmax;
        }
        break;
    case ViewportSize::Large:
        switch (axis) {
        case ViewportAxis::Width:
            return Unit::Lvw;
        case ViewportAxis::Height:
            return Unit::Lvh;
        case ViewportAxis::Min:
            return Unit::Lvmin;
        case ViewportAxis::Max:
            return Unit::Lvmax;
        }
        break;
    case ViewportSize::Dynamic:
        switch (axis) {
        case ViewportAxis::Width:
            return Unit::Dvw;
        case ViewportAxis::Height:
            return Unit::Dvh;
        case ViewportAxis::Min:
            return Unit::Dvmin;
        case ViewportAxis::Max:
            return Unit::Dvmax;
        }
        break;
    }
    return Unit::None;
}

// The Unit for a lower-case length suffix other than `px`/`%`, or None when the suffix is not a
// length unit layout resolves.
Unit relative_length_unit(std::string_view unit) noexcept {
    if (unit == "em") {
        return Unit::Em;
    }
    if (unit == "rem") {
        return Unit::Rem;
    }
    if (unit == "pt") {
        return Unit::Pt;
    }
    if (unit == "cqw") {
        return Unit::Cqw;
    }
    if (unit == "cqh") {
        return Unit::Cqh;
    }
    if (unit == "cqi") {
        return Unit::Cqi;
    }
    if (unit == "cqb") {
        return Unit::Cqb;
    }
    if (unit == "cqmin") {
        return Unit::Cqmin;
    }
    if (unit == "cqmax") {
        return Unit::Cqmax;
    }
    ViewportSize size = ViewportSize::Default;
    ViewportAxis axis = ViewportAxis::Width;
    if (parse_viewport_unit(unit, size, axis)) {
        return viewport_unit_for(size, axis);
    }
    return Unit::None;
}

bool assign_number_suffix(ComputedValue& value, float number, std::string_view suffix, bool count) {
    const std::string unit = lower(suffix);
    value.payload = float_bits(number);
    if (unit.empty()) {
        value.tag = ValueTag::Number;
        if (count) {
            count_parse(ParseKind::Number);
        }
        return true;
    }
    if (unit == "%") {
        value.tag = ValueTag::Percent;
        if (count) {
            count_parse(ParseKind::Number);
        }
        return true;
    }
    if (unit == "s") {
        value.tag = ValueTag::Time;
        value.unit = Unit::Seconds;
        if (count) {
            count_parse(ParseKind::Time);
        }
        return true;
    }
    if (unit == "ms") {
        value.tag = ValueTag::Time;
        value.unit = Unit::Millis;
        if (count) {
            count_parse(ParseKind::Time);
        }
        return true;
    }
    if (unit == "deg") {
        value.tag = ValueTag::Angle;
        value.unit = Unit::Deg;
        return true;
    }
    if (unit == "px") {
        value.tag = ValueTag::Length;
        value.unit = Unit::Px;
        if (count) {
            count_parse(ParseKind::Length);
        }
        return true;
    }
    if (const Unit relative = relative_length_unit(unit); relative != Unit::None) {
        value.tag = ValueTag::Length;
        value.unit = relative;
        if (count) {
            count_parse(ParseKind::Length);
        }
        return true;
    }
    return false;
}

} // namespace

namespace {

// Grid line/track grammars are open-ended token lists (`2 / span 3`, `[a] 100px [b]`): a bare
// number is a line index, not a length, and the grid engine reads the property text as tokens.
bool keeps_raw_text(PropertyId property) noexcept {
    switch (property) {
    case PropertyId::GridAutoColumns:
    case PropertyId::GridAutoFlow:
    case PropertyId::GridAutoRows:
    case PropertyId::GridColumn:
    case PropertyId::GridRow:
    case PropertyId::GridTemplateAreas:
    case PropertyId::GridTemplateColumns:
    case PropertyId::GridTemplateRows:
    case PropertyId::AnimationName:
    case PropertyId::ContainerName:
    case PropertyId::ViewTransitionName:
    case PropertyId::AnchorName:
        return true;
    default:
        return false;
    }
}

std::optional<ComputedValue> parse_typed_value_impl(PropertyId property, std::string_view text,
                                                    TypedTables& tables, bool count,
                                                    bool inline_values) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    if (property == PropertyId::Count || text.empty() || keeps_raw_text(property)) {
        return std::nullopt;
    }
    // Folded before any grammar below, so none of them needs its own `calc()`.
    const std::optional<std::string> folded = detail::fold_constant_math(text);
    if (folded) {
        text = *folded;
    }
    ComputedValue value;
    value.id = property;

    // Aggregate families (ADR-085 slice 5) parse once into the shared aggregate table; `none` and
    // the CSS-wide keywords stay keywords, and a hole falls through to the raw text fallback.
    const std::string lowered_text = lower(text);
    if (const AggregateKind kind = aggregate_kind_for(property); kind != AggregateKind::None) {
        if (!is_css_wide_keyword(lowered_text) && lowered_text != "none" &&
            !holds_deferred_color_call(lowered_text)) {
            if (const auto index = parse_and_intern(tables.aggregates, kind, text, count)) {
                value.tag = inline_values ? ValueTag::InlineRef : ValueTag::Ref;
                value.payload = *index;
                return value;
            }
        }
    }
    // `aspect-ratio` accepts a `<number> / <number>` ratio (CSS Sizing 4); it is stored as the
    // resolved ratio number so layout never parses the slash form (ADR-085 slice 7f).
    if (property == PropertyId::AspectRatio) {
        if (const std::size_t slash = text.find('/'); slash != std::string_view::npos) {
            float numerator = 0.0f;
            float denominator = 0.0f;
            std::string_view first_unit;
            std::string_view second_unit;
            if (split_number(trim_view(text.substr(0, slash)), numerator, first_unit) &&
                first_unit.empty() &&
                split_number(trim_view(text.substr(slash + 1)), denominator, second_unit) &&
                second_unit.empty() && denominator > 0.0f && std::isfinite(numerator)) {
                value.tag = ValueTag::Number;
                value.payload = float_bits(numerator / denominator);
                if (count) {
                    count_parse(ParseKind::Number);
                }
                return value;
            }
            return std::nullopt;
        }
    }

    // A math function that did not fold needs a context (computed_value_math.cpp).
    if (detail::takes_length_math(property) && detail::is_math_function(text)) {
        return detail::parse_length_math_value(property, text, tables, count, inline_values);
    }

    float number = 0.0f;
    std::string_view suffix;
    if (split_number(text, number, suffix)) {
        // `opacity: 75%` is the number 0.75 (CSS Color 4); every reader takes a number.
        if (property == PropertyId::Opacity && suffix == "%") {
            number /= 100.0f;
            suffix = {};
        }
        if (assign_number_suffix(value, number, suffix, count)) {
            return value;
        }
        return std::nullopt;
    }
    if (is_color_property(property)) {
        const std::string& lowered = lowered_text;
        if (!is_css_wide_keyword(lowered) && !holds_deferred_color_call(lowered)) {
            const ColorParseResult color = parse_color(text);
            if (color.ok) {
                value.tag = inline_values ? ValueTag::InlineColor : ValueTag::Color;
                value.unit = is_modern_color_syntax(text) ? Unit::ModernColor : Unit::None;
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
    detail::ensure_text_parsers_installed();
    return parse_typed_value_impl(property, text, tables, true, false);
}

std::optional<ComputedValue> parse_inline_typed_value(PropertyId property, std::string_view text) {
    detail::ensure_text_parsers_installed();
    return parse_typed_value_impl(property, text, inline_typed_tables(), true, true);
}

std::optional<ComputedValue> parse_typed_token_value(std::string_view text, TypedTables& tables) {
    detail::ensure_text_parsers_installed();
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
        if (!assign_number_suffix(value, number, suffix, true)) {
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
            value.unit = is_modern_color_syntax(text) ? Unit::ModernColor : Unit::None;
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

std::optional<ComputedValue> parse_length_component(std::string_view text, bool count) {
    const std::string_view trimmed = trim_view(text);
    float number = 0.0f;
    std::string_view suffix;
    if (!split_number(trimmed, number, suffix)) {
        return std::nullopt;
    }
    ComputedValue value;
    value.id = PropertyId::Count;
    if (!assign_number_suffix(value, number, suffix, count)) {
        return std::nullopt;
    }
    if (value.tag != ValueTag::Length && value.tag != ValueTag::Number &&
        value.tag != ValueTag::Percent) {
        return std::nullopt;
    }
    return value;
}

namespace detail {

std::optional<ComputedValue> parse_typed_default_value(PropertyId property, std::string_view text,
                                                       TypedTables& tables) {
    return parse_typed_value_impl(property, text, tables, false, false);
}

} // namespace detail

} // namespace tessera::ui::style
