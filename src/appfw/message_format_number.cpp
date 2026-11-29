// SPDX-License-Identifier: MIT
//
// MessageFormat number styles from a CLDR subset (docs/design/message-format.md section 8): locale
// separators, grouping, percent and currency layouts for common languages.

#include "message_format_locale.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::appfw::message_format_detail {
namespace {

constexpr std::string_view kNbsp = "\u00a0";

enum class Layout : std::uint8_t { Suffix, Prefix, PrefixSpaced };

struct NumberSymbols {
    std::string_view language;
    std::string_view group;
    std::string_view decimal;
    std::uint8_t
        min_grouping; // digits before the first separator appears (CLDR minimumGroupingDigits)
    std::string_view percent_gap; // between the number and `%`
    Layout currency;
};

constexpr NumberSymbols kSymbols[] = {
    {"en", ",", ".", 1, "", Layout::Prefix},
    {"ja", ",", ".", 1, "", Layout::Prefix},
    {"zh", ",", ".", 1, "", Layout::Prefix},
    {"ko", ",", ".", 1, "", Layout::Prefix},
    {"hi", ",", ".", 1, "", Layout::Prefix},
    {"th", ",", ".", 1, "", Layout::Prefix},
    {"he", ",", ".", 1, "", Layout::Suffix},
    {"de", ".", ",", 1, "\u00a0", Layout::Suffix},
    {"es", ".", ",", 2, "\u00a0", Layout::Suffix},
    {"it", ".", ",", 1, "", Layout::Suffix},
    {"pt", ".", ",", 1, "", Layout::PrefixSpaced},
    {"nl", ".", ",", 1, "", Layout::PrefixSpaced},
    {"id", ".", ",", 1, "", Layout::PrefixSpaced},
    {"tr", ".", ",", 1, "", Layout::Prefix},
    {"da", ".", ",", 1, "\u00a0", Layout::Suffix},
    {"fr", "\u202f", ",", 1, "\u202f", Layout::Suffix},
    {"ru", "\u00a0", ",", 1, "\u00a0", Layout::Suffix},
    {"uk", "\u00a0", ",", 1, "", Layout::Suffix},
    {"pl", "\u00a0", ",", 2, "", Layout::Suffix},
    {"cs", "\u00a0", ",", 1, "\u00a0", Layout::Suffix},
    {"sk", "\u00a0", ",", 1, "\u00a0", Layout::Suffix},
    {"sv", "\u00a0", ",", 1, "\u00a0", Layout::Suffix},
    {"nb", "\u00a0", ",", 1, "\u00a0", Layout::Suffix},
    {"fi", "\u00a0", ",", 1, "\u00a0", Layout::Suffix},
    {"bg", "\u00a0", ",", 2, "", Layout::Suffix},
};

struct Currency {
    std::string_view code;
    std::string_view symbol;
    std::uint8_t digits;
};

constexpr Currency kCurrencies[] = {
    {"USD", "$", 2},        {"EUR", "\u20ac", 2}, {"GBP", "\u00a3", 2}, {"JPY", "\u00a5", 0},
    {"CNY", "CN\u00a5", 2}, {"KRW", "\u20a9", 0}, {"INR", "\u20b9", 2}, {"BRL", "R$", 2},
    {"CAD", "CA$", 2},      {"AUD", "A$", 2},     {"MXN", "MX$", 2},    {"VND", "\u20ab", 0},
    {"CLP", "CLP", 0},      {"CHF", "CHF", 2},
};

// Region and language of a normalized tag (`en-IN`, `en_IN`).
struct TagParts {
    std::string language;
    std::string region;
};

TagParts split_tag(std::string_view locale) {
    TagParts parts;
    std::size_t i = 0;
    while (i < locale.size() && locale[i] != '-' && locale[i] != '_') {
        parts.language.push_back(
            static_cast<char>(std::tolower(static_cast<unsigned char>(locale[i]))));
        ++i;
    }
    // The region is the first two-letter subtag after the language (skips a script like `Hans`).
    while (i < locale.size()) {
        ++i;
        std::string subtag;
        while (i < locale.size() && locale[i] != '-' && locale[i] != '_') {
            subtag.push_back(
                static_cast<char>(std::toupper(static_cast<unsigned char>(locale[i]))));
            ++i;
        }
        if (subtag.size() == 2) {
            parts.region = subtag;
            break;
        }
    }
    return parts;
}

const NumberSymbols& symbols_for(const TagParts& tag) {
    for (const NumberSymbols& symbols : kSymbols) {
        if (symbols.language == tag.language) {
            return symbols;
        }
    }
    return kSymbols[0]; // root-like: en separators
}

std::string_view currency_symbol(const TagParts& tag, std::string_view code) {
    if (code == "USD") {
        if (tag.language == "fr") {
            return "$US";
        }
        if (tag.language == "es" || tag.language == "pt" || tag.language == "zh") {
            return "US$";
        }
    }
    if (code == "CNY" && (tag.language == "zh" || tag.language == "ja")) {
        return "\u00a5";
    }
    if (code == "CAD" && tag.region == "CA") {
        return "$";
    }
    if (code == "AUD" && tag.region == "AU") {
        return "$";
    }
    for (const Currency& currency : kCurrencies) {
        if (currency.code == code) {
            return currency.symbol;
        }
    }
    return code;
}

int currency_digits(std::string_view code) {
    for (const Currency& currency : kCurrencies) {
        if (currency.code == code) {
            return currency.digits;
        }
    }
    return 2;
}

bool set_precision(std::string_view token, NumberStyle& style) {
    // `.00`, `.0##`, `.##`: required zeros then optional hashes.
    std::size_t zeros = 0;
    std::size_t hashes = 0;
    std::size_t i = 1;
    while (i < token.size() && token[i] == '0') {
        ++zeros;
        ++i;
    }
    while (i < token.size() && token[i] == '#') {
        ++hashes;
        ++i;
    }
    if (i != token.size() || zeros + hashes > 9) {
        return false;
    }
    style.min_fraction = static_cast<std::uint8_t>(zeros);
    style.max_fraction = static_cast<std::uint8_t>(zeros + hashes);
    return true;
}

std::string_view trim(std::string_view text) {
    while (!text.empty() && text.front() == ' ') {
        text.remove_prefix(1);
    }
    while (!text.empty() && text.back() == ' ') {
        text.remove_suffix(1);
    }
    return text;
}

// Digits of |value| rounded to `max_fraction`, with trailing zeros trimmed down to `min_fraction`.
void fixed_digits(double magnitude, const NumberStyle& style, std::string& integer,
                  std::string& fraction) {
    std::array<char, 400> buffer{};
    const auto [end, ec] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), magnitude,
                                         std::chars_format::fixed, style.max_fraction);
    const std::string_view text = ec == std::errc{}
                                      ? std::string_view(buffer.data(), end - buffer.data())
                                      : std::string_view("0");
    const std::size_t dot = text.find('.');
    integer = std::string(text.substr(0, dot));
    fraction = dot == std::string_view::npos ? std::string() : std::string(text.substr(dot + 1));
    while (fraction.size() > style.min_fraction && fraction.back() == '0') {
        fraction.pop_back();
    }
}

std::string group_digits(const std::string& integer, const NumberSymbols& symbols,
                         const TagParts& tag, bool enabled) {
    const bool indian = tag.language == "hi" || tag.region == "IN";
    if (!enabled || integer.size() < 3U + symbols.min_grouping) {
        return integer;
    }
    std::string out;
    const std::size_t size = integer.size();
    for (std::size_t i = 0; i < size; ++i) {
        out.push_back(integer[i]);
        const std::size_t remaining = size - i - 1;
        if (remaining == 0) {
            break;
        }
        const bool boundary = indian ? remaining == 3 || (remaining > 3 && (remaining - 3) % 2 == 0)
                                     : remaining % 3 == 0;
        if (boundary) {
            out += symbols.group;
        }
    }
    return out;
}

} // namespace

bool parse_number_style(std::string_view text, NumberStyle& style) {
    text = trim(text);
    style = NumberStyle{};
    if (text == "integer") {
        style.max_fraction = 0;
        return true;
    }
    if (text == "percent") {
        style.kind = NumberKind::Percent;
        style.max_fraction = 0;
        return true;
    }
    if (!text.starts_with("::")) {
        return false;
    }
    text.remove_prefix(2);
    bool explicit_precision = false;
    while (!(text = trim(text)).empty()) {
        const std::size_t space = text.find(' ');
        const std::string_view token = text.substr(0, space);
        text = space == std::string_view::npos ? std::string_view() : text.substr(space);
        if (token == "percent") {
            style.kind = NumberKind::Percent;
            if (!explicit_precision) {
                style.max_fraction = 0;
            }
        } else if (token == "precision-integer") {
            style.min_fraction = 0;
            style.max_fraction = 0;
            explicit_precision = true;
        } else if (token == "group-off") {
            style.grouping = false;
        } else if (token.starts_with("currency/") && token.size() == 12) {
            const std::string_view code = token.substr(9);
            if (!std::all_of(code.begin(), code.end(),
                             [](char c) { return c >= 'A' && c <= 'Z'; })) {
                return false;
            }
            style.kind = NumberKind::Currency;
            std::copy(code.begin(), code.end(), style.currency.begin());
            if (!explicit_precision) {
                style.min_fraction = style.max_fraction =
                    static_cast<std::uint8_t>(currency_digits(code));
            }
        } else if (token.size() > 1 && token.front() == '.') {
            if (!set_precision(token, style)) {
                return false;
            }
            explicit_precision = true;
        } else {
            return false;
        }
    }
    return true;
}

std::string format_number(const NumberStyle& style, std::string_view locale, double value) {
    if (std::isnan(value)) {
        return "NaN";
    }
    const TagParts tag = split_tag(locale);
    const NumberSymbols& symbols = symbols_for(tag);
    const bool negative = std::signbit(value);
    if (std::isinf(value)) {
        return negative ? "-\u221e" : "\u221e";
    }
    double magnitude = std::fabs(value);
    if (style.kind == NumberKind::Percent) {
        magnitude *= 100.0;
    }
    std::string integer;
    std::string fraction;
    fixed_digits(magnitude, style, integer, fraction);
    std::string body = group_digits(integer, symbols, tag, style.grouping);
    if (!fraction.empty()) {
        body += symbols.decimal;
        body += fraction;
    }
    const bool zero = integer.find_first_not_of('0') == std::string::npos &&
                      fraction.find_first_not_of('0') == std::string::npos;
    std::string out = negative && !zero ? "-" : "";
    if (style.kind == NumberKind::Percent) {
        if (tag.language == "tr") {
            return out + "%" + body;
        }
        return out + body + std::string(symbols.percent_gap) + "%";
    }
    if (style.kind == NumberKind::Currency) {
        const std::string_view code(style.currency.data());
        const std::string_view symbol = currency_symbol(tag, code);
        const bool alphabetic = !symbol.empty() && symbol.back() >= 'A' && symbol.back() <= 'Z';
        switch (symbols.currency) {
        case Layout::Prefix:
            return out + std::string(symbol) + std::string(alphabetic ? kNbsp : "") + body;
        case Layout::PrefixSpaced:
            return out + std::string(symbol) + std::string(kNbsp) + body;
        case Layout::Suffix:
            return out + body + std::string(kNbsp) + std::string(symbol);
        }
    }
    return out + body;
}

} // namespace tessera::appfw::message_format_detail
