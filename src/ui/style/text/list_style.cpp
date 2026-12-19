// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/text/list_style.hpp"

#include <array>
#include <cstddef>
#include <utility>

namespace tessera::ui::style {
namespace {

using tessera::detail::trim;

constexpr std::array<std::pair<std::string_view, ListStyleType>, 11> kTypes{{
    {"none", ListStyleType::None},
    {"disc", ListStyleType::Disc},
    {"circle", ListStyleType::Circle},
    {"square", ListStyleType::Square},
    {"decimal", ListStyleType::Decimal},
    {"lower-alpha", ListStyleType::LowerAlpha},
    {"lower-latin", ListStyleType::LowerAlpha},
    {"upper-alpha", ListStyleType::UpperAlpha},
    {"upper-latin", ListStyleType::UpperAlpha},
    {"lower-roman", ListStyleType::LowerRoman},
    {"upper-roman", ListStyleType::UpperRoman},
}};

constexpr std::size_t kMaxMarkerImageBytes = 256;

// Bijective base 26: 1 is a, 26 is z, 27 is aa.
std::string alphabetic(std::uint32_t ordinal, char first) {
    std::string text;
    while (ordinal > 0) {
        --ordinal;
        text.insert(text.begin(), static_cast<char>(first + static_cast<char>(ordinal % 26)));
        ordinal /= 26;
    }
    return text;
}

std::string roman(std::uint32_t ordinal, bool upper) {
    struct Step {
        std::uint32_t value;
        const char* lower_text;
        const char* upper_text;
    };
    constexpr Step kSteps[] = {
        {1000, "m", "M"}, {900, "cm", "CM"}, {500, "d", "D"},  {400, "cd", "CD"}, {100, "c", "C"},
        {90, "xc", "XC"}, {50, "l", "L"},    {40, "xl", "XL"}, {10, "x", "X"},    {9, "ix", "IX"},
        {5, "v", "V"},    {4, "iv", "IV"},   {1, "i", "I"}};
    std::string text;
    for (const Step& step : kSteps) {
        while (ordinal >= step.value) {
            text += upper ? step.upper_text : step.lower_text;
            ordinal -= step.value;
        }
    }
    return text;
}

} // namespace

std::optional<ListStyleType> parse_list_style_type(std::string_view value) {
    const std::string_view word = trim(value);
    for (const auto& [name, type] : kTypes) {
        if (tessera::detail::equals_lower(word, name)) {
            return type;
        }
    }
    return std::nullopt;
}

bool is_supported_list_style_position(std::string_view value) {
    const std::string_view word = trim(value);
    return tessera::detail::equals_lower(word, "outside") ||
           tessera::detail::equals_lower(word, "inside");
}

bool is_bullet_marker(ListStyleType type) {
    return type == ListStyleType::Disc || type == ListStyleType::Circle ||
           type == ListStyleType::Square;
}

std::string list_marker_text(ListStyleType type, std::int32_t ordinal) {
    const std::string counter = format_counter_number(type, ordinal);
    return counter.empty() ? std::string() : counter + ". ";
}

std::string format_counter_number(ListStyleType type, std::int32_t ordinal) {
    std::string counter;
    switch (type) {
    case ListStyleType::None:
    case ListStyleType::Disc:
    case ListStyleType::Circle:
    case ListStyleType::Square:
        return {};
    case ListStyleType::Decimal:
        counter = std::to_string(ordinal);
        break;
    case ListStyleType::LowerAlpha:
        counter = ordinal < 1 ? std::to_string(ordinal)
                              : alphabetic(static_cast<std::uint32_t>(ordinal), 'a');
        break;
    case ListStyleType::UpperAlpha:
        counter = ordinal < 1 ? std::to_string(ordinal)
                              : alphabetic(static_cast<std::uint32_t>(ordinal), 'A');
        break;
    case ListStyleType::LowerRoman:
        counter = ordinal < 1 || ordinal > 3999 ? std::to_string(ordinal)
                                                : roman(static_cast<std::uint32_t>(ordinal), false);
        break;
    case ListStyleType::UpperRoman:
        counter = ordinal < 1 || ordinal > 3999 ? std::to_string(ordinal)
                                                : roman(static_cast<std::uint32_t>(ordinal), true);
        break;
    }
    return counter;
}

std::optional<ListStyleImage> parse_list_style_image(std::string_view value) {
    const std::string_view text = trim(value);
    if (tessera::detail::equals_lower(text, "none")) {
        return ListStyleImage{};
    }
    if (text.size() < 6 || !tessera::detail::equals_lower(text.substr(0, 4), "url(") ||
        text.back() != ')') {
        return std::nullopt;
    }
    std::string_view inner = trim(text.substr(4, text.size() - 5));
    if (inner.size() >= 2 && (inner.front() == '"' || inner.front() == '\'') &&
        inner.back() == inner.front()) {
        inner = inner.substr(1, inner.size() - 2);
    } else if (inner.find_first_of("\"'() \t\r\n\f") != std::string_view::npos) {
        return std::nullopt;
    }
    if (inner.empty() || inner.size() > kMaxMarkerImageBytes ||
        inner.find_first_of("\"'\n\r") != std::string_view::npos) {
        return std::nullopt;
    }
    return ListStyleImage{std::string(inner)};
}

} // namespace tessera::ui::style
