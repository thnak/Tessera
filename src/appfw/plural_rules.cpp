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

PluralCategory cardinal(std::string_view language, double n, std::int64_t i,
                        bool integral) noexcept {
    if (one_of(language, {"en", "de", "nl", "sv", "it", "fi", "et", "ca", "es"})) {
        return integral && i == 1 ? PluralCategory::One : PluralCategory::Other;
    }
    if (one_of(language, {"tr", "hu", "el", "bg", "nb", "nn", "no"})) {
        return n == 1.0 ? PluralCategory::One : PluralCategory::Other;
    }
    if (one_of(language, {"fr", "pt"})) {
        return i == 0 || i == 1 ? PluralCategory::One : PluralCategory::Other;
    }
    if (language == "ru" || language == "uk") {
        return slavic(i, integral, i % 10 == 1 && i % 100 != 11);
    }
    if (language == "pl") {
        return slavic(i, integral, i == 1);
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

PluralCategory ordinal_category(std::string_view language, std::int64_t i,
                                bool integral) noexcept {
    if (language != "en" || !integral) {
        return PluralCategory::Other;
    }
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
