// SPDX-License-Identifier: MIT
//
// Resolving a node's accessible name/value/description text for the builder: the author aria
// forms first, the hosted element's announcement (issue #1432 slice 4, section 10) as the fill,
// then the node's own fallbacks. Split out of a11y_tree.cpp, which is at its size limit. Internal
// to the accessibility implementation; not installed.

#pragma once

#include "a11y_aria.hpp"
#include "tessera/ui/accessibility/a11y_tree.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <optional>
#include <string_view>

namespace tessera::ui::a11y::detail {

// The node's painted static text, or empty when the node carries no text paint data.
[[nodiscard]] inline std::string_view paint_text(const Node& node) {
    const auto& data = node.paint_data();
    if (!data || data->kind != PaintKind::Text) {
        return {};
    }
    return data->text;
}

// The first node in the tree rooted at `root` carrying `id` as its element id, or nullptr.
inline Node* find_by_element_id(Node& root, std::string_view id) {
    if (root.element_id() == id) {
        return &root;
    }
    for (const auto& child : root.live_children()) {
        if (Node* const found = find_by_element_id(*child, id)) {
            return found;
        }
    }
    return nullptr;
}

// The text an `aria-labelledby`/`aria-describedby` reference list resolves to: the first id token
// naming a node in this tree contributes its `aria-label`, else its painted text.
inline std::string_view labelledby_name(Node& root, std::string_view ids) {
    std::size_t position = 0;
    while (position < ids.size()) {
        const std::size_t first = ids.find_first_not_of(" \t\r\n", position);
        if (first == std::string_view::npos) {
            break;
        }
        const std::size_t last = ids.find_first_of(" \t\r\n", first);
        const std::string_view token =
            ids.substr(first, (last == std::string_view::npos ? ids.size() : last) - first);
        if (Node* referenced = find_by_element_id(root, token)) {
            const std::string_view label = aria_value(*referenced, "aria-label");
            if (!label.empty()) {
                return label;
            }
            const std::string_view text = paint_text(*referenced);
            if (!text.empty()) {
                return text;
            }
        }
        if (last == std::string_view::npos) {
            break;
        }
        position = last;
    }
    return {};
}

// aria-label > aria-labelledby (first resolvable id in this tree) > painted text > placeholder >
// element name (section 10, slice 4) > element id. The element name slots UNDER the last author
// fallback (author written text beats the element's own announcement, exactly like the element
// role under the explicit role) but OVER the node `element_id`, which is not a name the author
// wrote for a screen reader.
inline std::string_view resolve_name(Node& root, const Node& node, Role role,
                                     const std::optional<NodeSemantics>& element_semantics) {
    const std::string_view label = aria_value(node, "aria-label");
    if (!label.empty()) {
        return label;
    }
    const std::string_view labelledby = aria_value(node, "aria-labelledby");
    if (!labelledby.empty()) {
        if (const std::string_view resolved = labelledby_name(root, labelledby);
            !resolved.empty()) {
            return resolved;
        }
    }
    const std::string_view text = paint_text(node);
    if (!text.empty() && role != Role::TextField && role != Role::Slider) {
        // A text field's text is its value; it is exposed as a last-resort name below instead
        // of shadowing the placeholder/id precedence.
        return text;
    }
    const std::string_view placeholder = aria_value(node, "aria-placeholder");
    if (!placeholder.empty()) {
        return placeholder;
    }
    if (role == Role::TextField || role == Role::Slider) {
        if (!text.empty()) {
            return text;
        }
    }
    if (element_semantics.has_value() && !element_semantics->name.empty()) {
        return element_semantics->name;
    }
    return node.element_id();
}

// `aria-description` wins over `aria-describedby` (the attribute is the author's own text; the
// reference is a fallback that names another node). The reference resolves like
// `aria-labelledby`: the first id token that names a node contributes its text. The element
// description (section 10, slice 4) fills only where neither author form resolves.
inline std::string_view resolve_description(Node& root, const Node& node,
                                            const std::optional<NodeSemantics>& element_semantics) {
    const std::string_view description = aria_value(node, "aria-description");
    if (!description.empty()) {
        return description;
    }
    const std::string_view referenced = labelledby_name(root, aria_value(node, "aria-describedby"));
    if (!referenced.empty()) {
        return referenced;
    }
    if (element_semantics.has_value()) {
        return element_semantics->description;
    }
    return {};
}

// Value precedence: a text field's value is its painted text; a slider/progress/meter reads
// `aria-valuetext` then `aria-valuenow`; the element value fills only where both derive nothing -
// so an element announcing `slider` with its own value text shows it, and an author
// `aria-valuetext` still wins.
inline std::string_view resolve_value(const Node& node, Role role,
                                      const std::optional<NodeSemantics>& element_semantics) {
    std::string_view derived;
    if (role == Role::TextField) {
        derived = paint_text(node);
    } else if (role == Role::Slider || role == Role::Progress || role == Role::Meter) {
        const std::string_view text = aria_value(node, "aria-valuetext");
        derived = !text.empty() ? text : aria_value(node, "aria-valuenow");
    }
    if (!derived.empty()) {
        return derived;
    }
    if (element_semantics.has_value()) {
        return element_semantics->value;
    }
    return {};
}

} // namespace tessera::ui::a11y::detail
