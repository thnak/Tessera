// SPDX-License-Identifier: MIT
//
// CLDR plural rules for the languages the table covers (docs/design/message-format.md section 3).
// Integer arithmetic only on the integer part; the rules cite the CLDR operands: i = integer part,
// v = number of visible fraction digits (here: 0 for an integral value, else nonzero).

#include "tessera/appfw/plural_rules.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string_view>

namespace tessera::appfw {
namespace {

std::string_view language_of(std::string_view tag) noexcept {
    const std::size_t separator = tag.find_first_of("_-");
    return separator == std::string_view::npos ? tag : tag.substr(0, separator);
}

bool one_of(std::string_view language, std::initializer_list<std::string_view> list) noexcept {
    for (const std::string_view item : list) {
        if (item == language) {
            return true;
        }
    }
    return false;
}

bool between(std::int64_t value, std::int64_t low, std::int64_t high) noexcept {
    return value >= low && value <= high;
}

// Slavic few/many shape shared by ru, uk and pl differs only in the `one` rule.
PluralCategory slavic(std::int64_t i, bool integral, bool one_rule) noexcept {
    if (!integral) {
        return PluralCategory::Other;
    }
    if (one_rule) {
        return PluralCategory::One;
    }
    if (between(i % 10, 2, 4) && !between(i % 100, 12, 14)) {
        return PluralCategory::Few;
    }
    return PluralCategory::Many;
}

// CLDR 42+ `many` of the Romance languages: a whole number of millions (`e = 0 and i != 0 and
// i % 1000000 = 0 and v = 0`). The compact-exponent operand `e` is not modelled, so the second
// clause of the rule never applies.
bool is_millions(std::int64_t i, bool integral) noexcept {
    return integral && i != 0 && i % 1000000 == 0;
}

// Languages whose `one` is "i = 1 and v = 0" and whose other categories are `other`.
constexpr std::initializer_list<std::string_view> kOneIntegerOne = {
    "en", "de", "nl", "sv", "fi", "et", "gl", "ast", "ur", "sw", "ia", "io", "yi", "fy", "lb"};
// "n = 1".
constexpr std::initializer_list<std::string_view> kOneNIsOne = {
    "tr", "hu", "el", "bg", "nb", "nn", "no", "af", "sq", "eu", "ka", "kk",
    "ky", "mn", "ne", "ta", "te", "ml", "uz", "az", "ha", "ps", "sd", "ug"};
// "i = 0 or n = 1".
constexpr std::initializer_list<std::string_view> kOneZeroOrOne = {"hi", "bn", "gu", "kn", "fa",
                                                                   "zu", "am", "as", "hy", "kab"};

PluralCategory cardinal(std::string_view language, double n, std::int64_t i,
                        bool integral) noexcept {
    if (one_of(language, kOneIntegerOne)) {
        return integral && i == 1 ? PluralCategory::One : PluralCategory::Other;
    }
    if (one_of(language, kOneNIsOne)) {
        return n == 1.0 ? PluralCategory::One : PluralCategory::Other;
    }
    if (one_of(language, kOneZeroOrOne)) {
        return i == 0 || n == 1.0 ? PluralCategory::One : PluralCategory::Other;
    }
    if (language == "es" || language == "ca") {
        if (is_millions(i, integral)) {
            return PluralCategory::Many;
        }
        return integral && i == 1 ? PluralCategory::One : PluralCategory::Other;
    }
    if (language == "it") {
        if (is_millions(i, integral)) {
            return PluralCategory::Many;
        }
        return integral && i == 1 ? PluralCategory::One : PluralCategory::Other;
    }
    if (language == "fr" || language == "pt") {
        if (is_millions(i, integral)) {
            return PluralCategory::Many;
        }
        return i == 0 || i == 1 ? PluralCategory::One : PluralCategory::Other;
    }
    if (language == "da") {
        return n == 1.0 || (!integral && i <= 1) ? PluralCategory::One : PluralCategory::Other;
    }
    if (language == "is") {
        return !integral || (i % 10 == 1 && i % 100 != 11) ? PluralCategory::One
                                                           : PluralCategory::Other;
    }
    if (language == "ru" || language == "uk" || language == "be") {
        return slavic(i, integral, i % 10 == 1 && i % 100 != 11);
    }
    if (language == "pl") {
        return slavic(i, integral, i == 1);
    }
    if (language == "hr" || language == "sr" || language == "bs") {
        // The fraction-digit clauses (`f`) are not modelled: a non-integral value is `other`.
        if (!integral) {
            return PluralCategory::Other;
        }
        if (i % 10 == 1 && i % 100 != 11) {
            return PluralCategory::One;
        }
        return between(i % 10, 2, 4) && !between(i % 100, 12, 14) ? PluralCategory::Few
                                                                  : PluralCategory::Other;
    }
    if (language == "cs" || language == "sk") {
        if (!integral) {
            return PluralCategory::Many;
        }
        if (i == 1) {
            return PluralCategory::One;
        }
        return between(i, 2, 4) ? PluralCategory::Few : PluralCategory::Other;
    }
    if (language == "sl") {
        if (!integral) {
            return PluralCategory::Few;
        }
        if (i % 100 == 1) {
            return PluralCategory::One;
        }
        if (i % 100 == 2) {
            return PluralCategory::Two;
        }
        return between(i % 100, 3, 4) ? PluralCategory::Few : PluralCategory::Other;
    }
    if (language == "he") {
        if (!integral) {
            return i == 0 ? PluralCategory::One : PluralCategory::Other;
        }
        return i == 1 ? PluralCategory::One : i == 2 ? PluralCategory::Two : PluralCategory::Other;
    }
    if (language == "lt") {
        if (!integral) {
            return PluralCategory::Many;
        }
        if (between(i % 100, 11, 19)) {
            return PluralCategory::Other;
        }
        if (i % 10 == 1) {
            return PluralCategory::One;
        }
        return between(i % 10, 2, 9) ? PluralCategory::Few : PluralCategory::Other;
    }
    if (language == "lv") {
        if (i % 10 == 0 || between(i % 100, 11, 19)) {
            return PluralCategory::Zero;
        }
        return integral && i % 10 == 1 && i % 100 != 11 ? PluralCategory::One
                                                        : PluralCategory::Other;
    }
    if (language == "ro" || language == "mo") {
        if (!integral) {
            return PluralCategory::Few;
        }
        if (i == 1) {
            return PluralCategory::One;
        }
        return i == 0 || between(i % 100, 1, 19) ? PluralCategory::Few : PluralCategory::Other;
    }
    if (language == "ga") {
        if (!integral) {
            return PluralCategory::Other;
        }
        if (i == 1) {
            return PluralCategory::One;
        }
        if (i == 2) {
            return PluralCategory::Two;
        }
        return between(i, 3, 6)    ? PluralCategory::Few
               : between(i, 7, 10) ? PluralCategory::Many
                                   : PluralCategory::Other;
    }
    if (language == "cy") {
        if (!integral) {
            return PluralCategory::Other;
        }
        switch (i) {
        case 0:
            return PluralCategory::Zero;
        case 1:
            return PluralCategory::One;
        case 2:
            return PluralCategory::Two;
        case 3:
            return PluralCategory::Few;
        case 6:
            return PluralCategory::Many;
        default:
            return PluralCategory::Other;
        }
    }
    if (language == "mt") {
        if (!integral) {
            return PluralCategory::Other;
        }
        if (i == 1) {
            return PluralCategory::One;
        }
        if (i == 2) {
            return PluralCategory::Two;
        }
        if (i == 0 || between(i % 100, 3, 10)) {
            return PluralCategory::Few;
        }
        return between(i % 100, 11, 19) ? PluralCategory::Many : PluralCategory::Other;
    }
    if (language == "ar") {
        if (!integral) {
            return PluralCategory::Other;
        }
        if (i == 0) {
            return PluralCategory::Zero;
        }
        if (i == 1) {
            return PluralCategory::One;
        }
        if (i == 2) {
            return PluralCategory::Two;
        }
        if (between(i % 100, 3, 10)) {
            return PluralCategory::Few;
        }
        return between(i % 100, 11, 99) ? PluralCategory::Many : PluralCategory::Other;
    }
    // ja, zh, ko, vi, th, id, ms and every language not in the table: one form.
    return PluralCategory::Other;
}

PluralCategory ordinal_category(std::string_view language, std::int64_t i, bool integral) noexcept {
    if (!integral) {
        return PluralCategory::Other;
    }
    if (language == "en") {
        if (i % 10 == 1 && i % 100 != 11) {
            return PluralCategory::One;
        }
        if (i % 10 == 2 && i % 100 != 12) {
            return PluralCategory::Two;
        }
        if (i % 10 == 3 && i % 100 != 13) {
            return PluralCategory::Few;
        }
        return PluralCategory::Other;
    }
    if (one_of(language, {"fr", "vi", "ro", "ms", "fil", "ga", "lo"})) {
        return i == 1 ? PluralCategory::One : PluralCategory::Other;
    }
    if (language == "sv") {
        return (i % 10 == 1 || i % 10 == 2) && i % 100 != 11 && i % 100 != 12
                   ? PluralCategory::One
                   : PluralCategory::Other;
    }
    if (language == "it") {
        return i == 11 || i == 8 || i == 80 || i == 800 ? PluralCategory::Many
                                                        : PluralCategory::Other;
    }
    if (language == "hu") {
        return i == 1 || i == 5 ? PluralCategory::One : PluralCategory::Other;
    }
    return PluralCategory::Other;
}

} // namespace

std::string_view plural_category_name(PluralCategory category) noexcept {
    switch (category) {
    case PluralCategory::Zero:
        return "zero";
    case PluralCategory::One:
        return "one";
    case PluralCategory::Two:
        return "two";
    case PluralCategory::Few:
        return "few";
    case PluralCategory::Many:
        return "many";
    case PluralCategory::Other:
        return "other";
    }
    return "other";
}

PluralCategory plural_category(std::string_view locale, double value, bool ordinal) noexcept {
    const std::string_view language = language_of(locale);
    const double n = std::fabs(value);
    if (!std::isfinite(n) || n >= 1e15) {
        return PluralCategory::Other;
    }
    const bool integral = n == std::floor(n);
    const auto i = static_cast<std::int64_t>(n);
    return ordinal ? ordinal_category(language, i, integral) : cardinal(language, n, i, integral);
}

} // namespace tessera::appfw
