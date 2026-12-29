// SPDX-License-Identifier: MIT
//
// The activation contract every pressable library control shares: a pointer click, Enter and Space
// each run the callback once (a `link` takes Enter, not Space, as in the browser); a disabled
// control runs none, keeps its name and reports `aria-disabled`.

#pragma once

#include "harness.hpp"

namespace library_behaviour {

template <typename Fix>
void expect_activation(Fix& f, std::string_view role, std::string_view label,
                       std::string_view token) {
    const std::string who = std::string(role) + " " + std::string(label);
    ui::Node* node = f.by(role, label);
    check(node != nullptr, who + ": exists");
    if (node == nullptr) {
        return;
    }
    (void)f.calls();
    f.click(node);
    check_eq(f.calls(), token, who + ": a click calls once");
    f.focus(f.by(role, label));
    f.press(key::kEnter);
    check_eq(f.calls(), token, who + ": Enter calls once");
    f.focus(f.by(role, label));
    f.press(key::kSpace);
    check_eq(f.calls(), role == "link" ? std::string_view{} : token, who + ": Space");
}

template <typename Fix>
void expect_disabled(Fix& f, std::string_view role, std::string_view label) {
    const std::string who = std::string(role) + " " + std::string(label);
    ui::Node* node = f.by(role, label);
    check(node != nullptr, who + ": exists while disabled");
    if (node == nullptr) {
        return;
    }
    check_eq(aria(node, "aria-disabled"), "true", who + ": reports disabled");
    (void)f.calls();
    f.click(node);
    f.focus(f.by(role, label));
    f.press(key::kEnter);
    f.press(key::kSpace);
    check_eq(f.calls(), "", who + ": disabled never calls");
}

} // namespace library_behaviour
