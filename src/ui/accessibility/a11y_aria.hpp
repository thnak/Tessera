// SPDX-License-Identifier: MIT
//
// Reading the `aria-*` attributes a node carries: the value, a count, the hidden/modal/live flags,
// and the modal-dialog search. Split out of a11y_tree.cpp, which is at its size limit.

#pragma once

#include "a11y_text.hpp"
#include "tessera/ui/accessibility/a11y_tree.hpp"
#include "tessera/ui/scene/node.hpp"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <system_error>

namespace tessera::ui::a11y::detail {

// First aria-* value for `name`, trimmed; empty when the node does not carry it.
inline std::string_view aria_value(const Node& node, std::string_view name) {
    for (const Node::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == name) {
            return detail::trim(attribute.value);
        }
    }
    return {};
}

// A positive integer `aria-*` value; 0 when absent or not a number (ARIA allows -1 for "unknown"
// set sizes, which this snapshot has no field for).
inline std::size_t aria_count(const Node& node, std::string_view name) {
    const std::string_view text = aria_value(node, name);
    std::size_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc() && end == text.data() + text.size() ? value : 0;
}

inline bool aria_hidden(const Node& node) {
    return detail::is_true(aria_value(node, "aria-hidden"));
}

// Explicit `aria-live` (off|polite|assertive; anything else is ignored) over the role's implicit
// live behaviour.
inline Live live_for(const Node& node, Role role) {
    const std::string_view value = aria_value(node, "aria-live");
    if (value == "polite") {
        return Live::Polite;
    }
    if (value == "assertive") {
        return Live::Assertive;
    }
    if (value == "off") {
        return Live::Off;
    }
    if (role == Role::Alert) {
        return Live::Assertive;
    }
    return role == Role::Status ? Live::Polite : Live::Off;
}

inline bool aria_modal(const Node& node) {
    return detail::is_true(aria_value(node, "aria-modal"));
}

// The last visible `aria-modal` node in tree order (a nested dialog wins over its ancestor), or
// nullptr. A hidden ancestor hides the dialog with it, so the walk stops at invisible nodes.
inline const Node* last_modal(const Node& node, std::uint64_t& visits) {
    ++visits;
    if (!node.rendered() || aria_hidden(node)) {
        return nullptr;
    }
    const Node* found = aria_modal(node) ? &node : nullptr;
    for (const auto& child : node.live_children()) {
        if (const Node* inner = last_modal(*child, visits)) {
            found = inner;
        }
    }
    return found;
}

} // namespace tessera::ui::a11y::detail
