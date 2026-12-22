// SPDX-License-Identifier: MIT
//
// What `--state` and `--click` do to a page before it is captured: a pseudo-state forced on every
// button, and one node activated as an accessibility invoke would.

#pragma once

#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace gallery {

namespace ui = tessera::ui;

inline void collect_buttons(ui::Node& node, std::vector<ui::Node*>& out) {
    if (node.role() == "button" && node.focusable() &&
        !ui::style::has_state(node.pseudo_state(), ui::style::PseudoState::Disabled) &&
        node.class_name().find("tbtn-disabled") == std::string_view::npos) {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        collect_buttons(*child, out);
    }
}

// Forces the requested pseudo-state on every enabled Button; the stylesheet rules are the ones a
// real pointer or keyboard focus would trigger.
inline void apply_state(ui::Node& root, std::string_view state) {
    ui::style::PseudoState bits = ui::style::PseudoState::None;
    if (state == "hover") {
        bits = ui::style::PseudoState::Hover;
    } else if (state == "active") {
        bits = ui::style::PseudoState::Hover | ui::style::PseudoState::Active;
    } else if (state == "focus") {
        bits = ui::style::PseudoState::Focus | ui::style::PseudoState::FocusVisible;
    }
    if (bits == ui::style::PseudoState::None) {
        return;
    }
    std::vector<ui::Node*> buttons;
    collect_buttons(root, buttons);
    for (ui::Node* button : buttons) {
        button->set_pseudo_state(bits, true);
    }
}

inline bool has_class(const ui::Node& node, std::string_view token) {
    std::string_view classes = node.class_name();
    while (!classes.empty()) {
        const std::size_t end = classes.find(' ');
        const std::string_view word = classes.substr(0, end);
        if (word == token) {
            return true;
        }
        classes = end == std::string_view::npos ? std::string_view{} : classes.substr(end + 1);
    }
    return false;
}

inline ui::Node* find_by_class(ui::Node& node, std::string_view token, int& skip) {
    if (has_class(node, token) && skip-- == 0) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_by_class(*child, token, skip)) {
            return found;
        }
    }
    return nullptr;
}

// `--click C[:N]`: activates the Nth node with class C the way an accessibility invoke does, so the
// page's generated onClick handler runs and its state change reaches the next frame.
inline void apply_click(ui::Node& root, const std::string& spec) {
    if (spec.empty()) {
        return;
    }
    const std::size_t colon = spec.find(':');
    int skip = colon == std::string::npos ? 0 : std::atoi(spec.c_str() + colon + 1);
    ui::Node* target = find_by_class(root, std::string_view(spec).substr(0, colon), skip);
    if (target == nullptr) {
        std::cerr << "gallery: --click found no node `" << spec << "`\n";
        std::exit(2);
    }
    ui::Event event;
    event.type = ui::EventType::Click;
    event.click_source = ui::ClickSource::Accessibility;
    (void)ui::dispatch_event_to(*target, event);
}

} // namespace gallery
