// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/ui/text/font_family.hpp"

#include <algorithm>
#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <vector>

namespace tessera::ui::text {
namespace {

struct FamilyTable {
    std::mutex mutex;
    // A deque: `resolve_font_families` hands out spans, so an entry never moves.
    std::deque<std::vector<std::string>> lists;
    std::map<std::vector<std::string>, std::uint8_t> ids;
    std::atomic<std::uint64_t> dropped{0};
};

FamilyTable& table() {
    static FamilyTable instance;
    return instance;
}

} // namespace

std::string normalize_font_family_name(std::string_view name) {
    name = tessera::detail::trim(name);
    if (name.size() >= 2 && (name.front() == '"' || name.front() == '\'') &&
        name.back() == name.front()) {
        name = tessera::detail::trim(name.substr(1, name.size() - 2));
    }
    std::string result;
    result.reserve(name.size());
    bool space = false;
    for (const char c : name) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f') {
            space = !result.empty();
            continue;
        }
        if (space) {
            result.push_back(' ');
            space = false;
        }
        result.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    }
    return result;
}

FontFamilyId intern_font_families(std::string_view css_list) {
    std::vector<std::string> names;
    std::size_t begin = 0;
    char quote = '\0';
    for (std::size_t i = 0; i <= css_list.size() && names.size() < kMaxFontFamilyNames; ++i) {
        // A comma inside a quoted name belongs to the name.
        if (i < css_list.size() && quote != '\0') {
            quote = css_list[i] == quote ? '\0' : quote;
            continue;
        }
        if (i < css_list.size() && (css_list[i] == '"' || css_list[i] == '\'')) {
            quote = css_list[i];
            continue;
        }
        if (i == css_list.size() || css_list[i] == ',') {
            std::string name = normalize_font_family_name(css_list.substr(begin, i - begin));
            if (!name.empty()) {
                names.push_back(std::move(name));
            }
            begin = i + 1;
        }
    }
    if (names.empty()) {
        return {};
    }
    FamilyTable& families = table();
    const std::scoped_lock lock(families.mutex);
    if (const auto found = families.ids.find(names); found != families.ids.end()) {
        return FontFamilyId{found->second};
    }
    if (families.lists.size() >= kMaxInternedFontFamilies) {
        families.dropped.fetch_add(1, std::memory_order_relaxed);
        return {};
    }
    families.lists.push_back(names);
    const auto id = static_cast<std::uint8_t>(families.lists.size());
    families.ids.emplace(std::move(names), id);
    return FontFamilyId{id};
}

std::span<const std::string> resolve_font_families(FontFamilyId id) {
    if (id.value == 0) {
        return {};
    }
    FamilyTable& families = table();
    const std::scoped_lock lock(families.mutex);
    if (id.value > families.lists.size()) {
        return {};
    }
    return families.lists[id.value - 1U];
}

std::uint64_t font_families_intern_dropped() noexcept {
    return table().dropped.load(std::memory_order_relaxed);
}

} // namespace tessera::ui::text
