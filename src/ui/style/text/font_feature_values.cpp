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
using tessera::detail::lower;
using tessera::detail::trim;

namespace detail {

// A family name as the table keys it: trimmed, lower-cased and without one pair of surrounding
// quotes, with internal whitespace collapsed so `"Font  One"` and `font one` name one family.
std::string normalize_family(std::string_view text) {
    std::string_view value = trim(text);
    if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') &&
        value.back() == value.front()) {
        value = trim(value.substr(1, value.size() - 2));
    }
    std::string out;
    out.reserve(value.size());
    bool pending_space = false;
    for (const char c : value) {
        if (tessera::detail::is_css_whitespace(c)) {
            pending_space = !out.empty();
            continue;
        }
        if (pending_space) {
            out.push_back(' ');
            pending_space = false;
        }
        out.push_back(tessera::detail::ascii_lower(c));
    }
    return out;
}

std::string normalize_name(std::string_view text) {
    return lower(trim(text));
}

} // namespace detail

namespace {

using detail::normalize_family;
using detail::normalize_name;

} // namespace

void FontFeatureValuesTable::insert(std::string_view family, FontFeatureValuesKind kind,
                                    std::string_view name, std::vector<std::uint32_t> values) {
    const std::string key = normalize_family(family);
    const std::string alias = normalize_name(name);
    for (Entry& entry : entries_) {
        if (entry.family == key && entry.kind == kind && entry.name == alias) {
            entry.values = std::move(values); // the later definition wins
            return;
        }
    }
    entries_.push_back(Entry{key, kind, alias, std::move(values)});
}

void FontFeatureValuesTable::add(const FontFeatureValuesBlock& block) {
    for (const FontFeatureValueAlias& alias : block.aliases) {
        insert(block.family, alias.kind, alias.name, alias.values);
    }
}

void FontFeatureValuesTable::merge(const FontFeatureValuesTable& other) {
    for (const Entry& entry : other.entries_) {
        insert(entry.family, entry.kind, entry.name, entry.values);
    }
}

const std::vector<std::uint32_t>* FontFeatureValuesTable::find(std::string_view family_list,
                                                               FontFeatureValuesKind kind,
                                                               std::string_view name) const {
    if (entries_.empty()) {
        return nullptr;
    }
    const std::string alias = normalize_name(name);
    // Split the computed `font-family` list on top-level commas and try each family in order.
    std::size_t begin = 0;
    char quote = '\0';
    const auto lookup = [&](std::string_view family) -> const std::vector<std::uint32_t>* {
        const std::string key = normalize_family(family);
        for (const Entry& entry : entries_) {
            if (entry.family == key && entry.kind == kind && entry.name == alias) {
                return &entry.values;
            }
        }
        return nullptr;
    };
    for (std::size_t i = 0; i <= family_list.size(); ++i) {
        const char c = i < family_list.size() ? family_list[i] : ',';
        if (quote != '\0') {
            if (c == quote) {
                quote = '\0';
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == ',') {
            if (const auto* found = lookup(family_list.substr(begin, i - begin))) {
                return found;
            }
            begin = i + 1;
        }
    }
    return nullptr;
}

} // namespace tessera::ui::style
