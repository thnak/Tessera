// SPDX-License-Identifier: MIT

#include "font_feature_values_internal.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/text/font_feature_values.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::style {
namespace {

using detail::normalize_family;
using detail::normalize_name;

using tessera::detail::lower;
using tessera::detail::trim;

constexpr std::uint32_t kMaxIndex = 0xFFFFU;
constexpr std::uint32_t kMaxStyleset = 20U;
constexpr std::uint32_t kMaxCharacterVariant = 99U;

bool is_ident(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    for (const char c : text) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool parse_index(std::string_view text, std::uint32_t max, std::uint32_t& out) {
    const std::string_view value = trim(text);
    if (value.empty()) {
        return false;
    }
    std::uint32_t number = 0;
    for (const char c : value) {
        if (c < '0' || c > '9' || number > kMaxIndex) {
            return false;
        }
        number = number * 10U + static_cast<std::uint32_t>(c - '0');
    }
    if (number > max) {
        return false;
    }
    out = number;
    return true;
}

// Splits a `<integer>#` value on commas and whitespace.
std::vector<std::string_view> split_numbers(std::string_view text) {
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (tessera::detail::is_css_whitespace(text[i]) || text[i] == ',')) {
            ++i;
        }
        const std::size_t begin = i;
        while (i < text.size() && !tessera::detail::is_css_whitespace(text[i]) && text[i] != ',') {
            ++i;
        }
        if (i > begin) {
            out.push_back(text.substr(begin, i - begin));
        }
    }
    return out;
}

std::optional<FontFeatureValuesKind> kind_named(std::string_view name) {
    if (name == "stylistic") {
        return FontFeatureValuesKind::Stylistic;
    }
    if (name == "styleset") {
        return FontFeatureValuesKind::Styleset;
    }
    if (name == "character-variant") {
        return FontFeatureValuesKind::CharacterVariant;
    }
    if (name == "swash") {
        return FontFeatureValuesKind::Swash;
    }
    if (name == "ornaments") {
        return FontFeatureValuesKind::Ornaments;
    }
    if (name == "annotation") {
        return FontFeatureValuesKind::Annotation;
    }
    return std::nullopt;
}

// One `<name>: <integer>` entry of a category block. False when the entry is malformed, so the
// caller skips it.
bool parse_alias(FontFeatureValuesKind kind, std::string_view text, FontFeatureValueAlias& alias) {
    const std::size_t colon = text.find(':');
    if (colon == std::string_view::npos) {
        return false;
    }
    const std::string_view name = trim(text.substr(0, colon));
    if (!is_ident(name)) {
        return false;
    }
    alias.kind = kind;
    alias.name = normalize_name(name);
    alias.values.clear();
    const std::string_view value = trim(text.substr(colon + 1));
    if (kind == FontFeatureValuesKind::Styleset) {
        // A stylistic set name maps to one or more ss01..ss20 indices.
        for (const std::string_view piece : split_numbers(value)) {
            std::uint32_t index = 0;
            if (!parse_index(piece, kMaxStyleset, index)) {
                return false;
            }
            alias.values.push_back(index);
        }
        return !alias.values.empty();
    }
    // Every other category names exactly one feature index.
    std::uint32_t index = 0;
    const std::uint32_t max =
        kind == FontFeatureValuesKind::CharacterVariant ? kMaxCharacterVariant : kMaxIndex;
    const std::vector<std::string_view> pieces = split_numbers(value);
    if (pieces.size() != 1 || !parse_index(pieces.front(), max, index)) {
        return false;
    }
    alias.values.push_back(index);
    return true;
}

// Splits `text` on ';' at quotation depth 0.
std::vector<std::string_view> split_declarations(std::string_view text) {
    std::vector<std::string_view> out;
    std::size_t begin = 0;
    char quote = '\0';
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quote != '\0') {
            if (c == quote) {
                quote = '\0';
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == ';') {
            out.push_back(text.substr(begin, i - begin));
            begin = i + 1;
        }
    }
    out.push_back(text.substr(begin));
    return out;
}

} // namespace

FontFeatureValuesParseResult parse_font_feature_values(const AtRule& at_rule) {
    FontFeatureValuesParseResult result;
    result.block.family = normalize_family(at_rule.prelude);
    if (!at_rule.has_block || result.block.family.empty()) {
        result.ok = false;
        return result;
    }

    const StyleSheet nested = parse_stylesheet(at_rule.block);
    for (const AtRule& category : nested.at_rules) {
        const auto kind = kind_named(lower(trim(category.name)));
        if (!kind || !category.has_block) {
            continue; // an unknown category rule is ignored
        }
        for (const std::string_view entry : split_declarations(category.block)) {
            if (trim(entry).empty()) {
                continue;
            }
            FontFeatureValueAlias alias;
            if (parse_alias(*kind, entry, alias)) {
                result.block.aliases.push_back(std::move(alias));
            }
        }
    }
    return result;
}

} // namespace tessera::ui::style
