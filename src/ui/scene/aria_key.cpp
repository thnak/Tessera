// SPDX-License-Identifier: MIT
//
// The closed ARIA vocabulary of ADR-086 slice 86d: key spellings, role spellings (with the
// aliases `a11y::role_from_string` accepts) and the set-time parse of the boolean, enumerated and
// live-region states. The tables have no entries outside the canonical list, so adding a key or a
// role is one line in the table and one enumerator, checked by static_assert against `kCount`.

#include "tessera/ui/scene/aria_key.hpp"

#include <array>
#include <cstddef>

namespace tessera::ui {
namespace {

constexpr std::array<std::string_view, static_cast<std::size_t>(AriaKey::kCount)> kKeyNames = {
    "", // Unknown
    "aria-label",
    "aria-labelledby",
    "aria-describedby",
    "aria-description",
    "aria-controls",
    "aria-level",
    "aria-start",
    "aria-reversed",
    "aria-value",
    "aria-colspan",
    "aria-rowspan",
    "aria-href",
    "aria-current",
    "aria-for",
    "aria-hidden",
    "aria-disabled",
    "aria-selected",
    "aria-expanded",
    "aria-haspopup",
    "aria-busy",
    "aria-invalid",
    "aria-readonly",
    "aria-required",
    "aria-pressed",
    "aria-modal",
    "aria-live",
    "aria-orientation",
    "aria-checked",
    "aria-valuenow",
    "aria-valuemin",
    "aria-valuemax",
    "aria-valuetext",
    "aria-sort",
    "aria-multiselectable",
    "aria-rowcount",
    "aria-colcount",
    "aria-rowindex",
    "aria-colindex",
    "aria-setsize",
    "aria-posinset",
    "aria-placeholder",
};
static_assert(kKeyNames.size() == static_cast<std::size_t>(AriaKey::kCount),
              "every AriaKey enumerator needs one spelling");

constexpr std::string_view kTrue = "true";
constexpr std::string_view kFalse = "false";
constexpr std::string_view kMixed = "mixed";
constexpr std::string_view kGrammar = "grammar";
constexpr std::string_view kSpelling = "spelling";
constexpr std::string_view kPolite = "polite";
constexpr std::string_view kAssertive = "assertive";
constexpr std::string_view kOff = "off";

constexpr bool is_space(char c) noexcept {
    switch (c) {
    case ' ':
    case '\t':
    case '\n':
    case '\r':
    case '\f':
    case '\v':
        return true;
    default:
        return false;
    }
}

constexpr std::string_view trim_ascii(std::string_view text) noexcept {
    std::size_t first = 0;
    while (first < text.size() && is_space(text[first])) {
        ++first;
    }
    std::size_t last = text.size();
    while (last > first && is_space(text[last - 1])) {
        --last;
    }
    return text.substr(first, last - first);
}

constexpr char lower_ascii(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

constexpr bool equal_ci(std::string_view lhs, std::string_view rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (lower_ascii(lhs[i]) != lower_ascii(rhs[i])) {
            return false;
        }
    }
    return true;
}

// The canonical ARIA spellings, in `AriaRole` order (matching `a11y::Role`).
constexpr std::array<std::string_view, static_cast<std::size_t>(AriaRole::kCount)> kRoleNames = {
    "generic",   "presentation", "button",   "link",     "text",        "heading",  "img",
    "textbox",   "checkbox",     "radio",    "switch",   "slider",      "progress", "meter",
    "list",      "listitem",     "listbox",  "option",   "tab",         "tablist",  "tabpanel",
    "dialog",    "alertdialog",  "menu",     "menuitem", "scroll view", "tooltip",  "alert",
    "paragraph", "group",        "status",   "table",    "row",         "cell",     "columnheader",
    "rowheader", "rowgroup",     "treegrid", "menubar",
};
static_assert(kRoleNames.size() == static_cast<std::size_t>(AriaRole::kCount),
              "every AriaRole enumerator needs one canonical spelling");

struct RoleAlias {
    std::string_view name;
    AriaRole role;
};

inline constexpr std::array<RoleAlias, 13> kRoleAliases = {{
    {"image", AriaRole::Image},
    {"img", AriaRole::Image},
    {"text field", AriaRole::TextField},
    {"textfield", AriaRole::TextField},
    {"progressbar", AriaRole::Progress},
    {"list item", AriaRole::ListItem},
    {"tab panel", AriaRole::TabPanel},
    {"menu item", AriaRole::MenuItem},
    {"scrollview", AriaRole::ScrollView},
    {"none", AriaRole::Presentation},
    {"radiogroup", AriaRole::Group},
    {"grid", AriaRole::Table},
    {"gridcell", AriaRole::Cell},
}};

constexpr AriaLive live_from_text(std::string_view value) noexcept {
    if (value == kPolite) {
        return AriaLive::Polite;
    }
    if (value == kAssertive) {
        return AriaLive::Assertive;
    }
    if (value == kOff) {
        return AriaLive::Off;
    }
    return AriaLive::Implicit;
}

} // namespace

std::string_view aria_key_name(AriaKey key) noexcept {
    const auto index = static_cast<std::size_t>(key);
    return index < kKeyNames.size() ? kKeyNames[index] : std::string_view{};
}

AriaKey aria_key_from_name(std::string_view name) noexcept {
    for (std::size_t index = 1; index < kKeyNames.size(); ++index) {
        if (name == kKeyNames[index]) {
            return static_cast<AriaKey>(index);
        }
    }
    return AriaKey::Unknown;
}

AriaRole aria_role_from_name(std::string_view name) noexcept {
    const std::string_view value = trim_ascii(name);
    for (std::size_t index = 0; index < kRoleNames.size(); ++index) {
        if (equal_ci(value, kRoleNames[index])) {
            return static_cast<AriaRole>(index);
        }
    }
    for (const RoleAlias& alias : kRoleAliases) {
        if (equal_ci(value, alias.name)) {
            return alias.role;
        }
    }
    return AriaRole::Generic;
}

std::string_view aria_role_name(AriaRole role) noexcept {
    const auto index = static_cast<std::size_t>(role);
    return index < kRoleNames.size() ? kRoleNames[index] : kRoleNames.front();
}

void AriaState::update(AriaKey key, std::string_view value) noexcept {
    const std::string_view text = trim_ascii(value);
    switch (key) {
    case AriaKey::Hidden:
        assign(kHidden, equal_ci(text, kTrue));
        break;
    case AriaKey::Modal:
        assign(kModal, equal_ci(text, kTrue));
        break;
    case AriaKey::Disabled:
        assign(kDisabled, equal_ci(text, kTrue));
        break;
    case AriaKey::Selected:
        assign(kSelected, equal_ci(text, kTrue));
        break;
    case AriaKey::Expanded:
        assign(kExpanded, equal_ci(text, kTrue));
        assign(kExpandable, equal_ci(text, kTrue) || equal_ci(text, kFalse));
        break;
    case AriaKey::Checked:
        assign(kChecked, equal_ci(text, kTrue) || equal_ci(text, kMixed));
        break;
    case AriaKey::Current:
        assign(kCurrent, !text.empty() && !equal_ci(text, kFalse));
        break;
    case AriaKey::HasPopup:
        assign(kHasPopup, !text.empty() && !equal_ci(text, kFalse));
        break;
    case AriaKey::Invalid:
        assign(kInvalid,
               equal_ci(text, kTrue) || equal_ci(text, kGrammar) || equal_ci(text, kSpelling));
        break;
    case AriaKey::Live:
        live_ = static_cast<std::uint8_t>(live_from_text(text));
        break;
    default:
        break;
    }
}

void AriaState::clear(AriaKey key) noexcept {
    switch (key) {
    case AriaKey::Hidden:
        assign(kHidden, false);
        break;
    case AriaKey::Modal:
        assign(kModal, false);
        break;
    case AriaKey::Disabled:
        assign(kDisabled, false);
        break;
    case AriaKey::Selected:
        assign(kSelected, false);
        break;
    case AriaKey::Expanded:
        assign(kExpanded, false);
        assign(kExpandable, false);
        break;
    case AriaKey::Checked:
        assign(kChecked, false);
        break;
    case AriaKey::Current:
        assign(kCurrent, false);
        break;
    case AriaKey::HasPopup:
        assign(kHasPopup, false);
        break;
    case AriaKey::Invalid:
        assign(kInvalid, false);
        break;
    case AriaKey::Live:
        live_ = static_cast<std::uint8_t>(AriaLive::Implicit);
        break;
    default:
        break;
    }
}

} // namespace tessera::ui
