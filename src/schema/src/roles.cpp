// SPDX-License-Identifier: MIT

// The WAI-ARIA role tokens accepted by `role` (docs/specs/jsx-intrinsics-v1/common-and-events.md
// section 1.1). Split from common.cpp at issue #1210 so the popover attribute family could land
// without taking that file over the 500-line hard limit.

#include "tables.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <string_view>

namespace tessera::schema::internal {
namespace {

template<typename Row, std::size_t N> constexpr std::span<const Row> rows(const Row (&list)[N]) {
    return std::span<const Row>(list, N);
}

constexpr std::string_view kRoleTokens[] = {
    "generic",     "presentation", "none",       "button",   "link",         "heading",
    "img",         "textbox",      "checkbox",   "radio",    "switch",       "slider",
    "progressbar", "meter",        "list",       "listitem", "tab",          "tabpanel",
    "dialog",      "menu",         "menuitem",   "tooltip",  "alert",        "alertdialog",
    "paragraph",   "table",        "row",        "cell",     "columnheader", "rowheader",
    "rowgroup",    "group",        "radiogroup", "status",   "tablist",      "listbox",
    "option",      "grid",         "gridcell",   "treegrid",      "menubar",
};

static_assert(std::size(kRoleTokens) == 41, "the role token list of common-and-events.md 1.1");

} // namespace

std::span<const std::string_view> role_token_table() {
    return rows(kRoleTokens);
}

} // namespace tessera::schema::internal
