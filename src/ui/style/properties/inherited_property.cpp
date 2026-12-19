// SPDX-License-Identifier: MIT
//
// Which properties inherit (stylesheet-v1 section 7): the registry's inherited longhands, the
// `font-` family and custom properties. Split from cascade.cpp, which is at its line limit.

#include "tessera/ui/style/properties/cascade.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string_view>

namespace tessera::ui::style {

namespace {

// `border-collapse`, `border-spacing` and `caption-side` are inherited in CSS and registered so in
// the property registry (issue #1073): a cell has to see its table's `border-collapse` to leave its
// borders to the table's resolved lines. Sorted by byte value so the lookup is a binary search
// rather than a linear scan: this runs once per property of every parent style, i.e. ~120 times
// per node per style pass (security review finding P1). The `static_assert` keeps the order honest.
constexpr std::string_view kInherited[] = {
    "accent-color",
    "border-collapse",
    "border-spacing",
    "caption-side",
    "caret-color",
    "color",
    "color-scheme",
    "cursor",
    "direction",
    "fill",
    "font",
    "font-family",
    "font-size",
    "font-stretch",
    "font-style",
    "font-variant",
    "font-weight",
    "hyphens",
    "letter-spacing",
    "line-height",
    "list-style-image",
    "list-style-position",
    "list-style-type",
    "overflow-wrap",
    "pointer-events",
    "scrollbar-color",
    "stroke",
    "stroke-linecap",
    "stroke-width",
    "text-align",
    "text-decoration-color",
    "text-decoration-line",
    "text-decoration-style",
    "text-decoration-thickness",
    "text-indent",
    "text-transform",
    "text-wrap",
    "user-select",
    "visibility",
    "white-space",
    "white-space-collapse",
    "word-break",
    "word-spacing",
    "writing-mode",
};

constexpr bool inherited_list_is_sorted() {
    for (std::size_t i = 1; i < std::size(kInherited); ++i) {
        if (!(kInherited[i - 1] < kInherited[i])) {
            return false;
        }
    }
    return true;
}

static_assert(inherited_list_is_sorted(), "kInherited must stay sorted for binary search");

// kInheritedBegin[c - 'a'] is the first kInherited index whose first letter is >= c, so the entries
// that start with c are [kInheritedBegin[c - 'a'], kInheritedBegin[c - 'a' + 1]): at most four. The
// cascade asks this of every property of every parent (~100 per node), and a binary search with a
// full string compare per step was the single largest cost of a cold style pass (about a tenth).
constexpr std::array<std::uint8_t, 27> inherited_letter_bounds() {
    std::array<std::uint8_t, 27> bounds{};
    std::size_t entry = 0;
    for (std::size_t letter = 0; letter < 26; ++letter) {
        while (entry < std::size(kInherited) &&
               static_cast<std::size_t>(kInherited[entry].front() - 'a') < letter) {
            ++entry;
        }
        bounds[letter] = static_cast<std::uint8_t>(entry);
    }
    bounds[26] = static_cast<std::uint8_t>(std::size(kInherited));
    return bounds;
}

constexpr std::array<std::uint8_t, 27> kInheritedBegin = inherited_letter_bounds();

} // namespace

bool is_inherited_property(std::string_view property) {
    if (property.empty()) {
        return false;
    }
    const char first = property.front();
    if (first == '-') {
        return property.size() >= 2 && property[1] == '-'; // a custom property
    }
    if (first < 'a' || first > 'z') {
        return false; // every registered name starts with a lower-case letter
    }
    const std::size_t letter = static_cast<std::size_t>(first - 'a');
    for (std::size_t index = kInheritedBegin[letter]; index < kInheritedBegin[letter + 1];
         ++index) {
        if (kInherited[index] == property) {
            return true;
        }
    }
    return property.starts_with("font-");
}

} // namespace tessera::ui::style
