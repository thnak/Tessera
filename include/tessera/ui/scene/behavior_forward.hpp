// SPDX-License-Identifier: MIT

// The owner half of the behavior seam (issue #1183, behavior-hooks-v1.md section 9).
//
// A generated base declares `attach_behaviors(router)` / `refresh_behaviors()` /
// `detach_behaviors()` / `dispatch_behavior_accelerator(fired)` when it has behaviors of its own or
// composes components that do (nested forwarding is generated, #1174). An owner (window driver,
// TestApp, hosts) does not know whether its root has the seam, so it calls through these helpers:
// each calls the member when the component has it and does nothing otherwise. The check is a
// requires-expression inside a function template, evaluated per type.

#pragma once

#include "tessera/ui/scene/input_dispatch.hpp"

#include <cstdint>

namespace tessera::ui {

template<class Component> void attach_behaviors_of(Component& component, InputRouter& router) {
    if constexpr (requires { component.attach_behaviors(router); }) {
        component.attach_behaviors(router);
    }
}

// The root half of the focus lend: a generated base lends its own `focus_manager_` in
// attach_behaviors and forwards to instances, but a root whose only focus need is its own (no
// behavior seam below it) has no attach to ride, so the owner lends it directly. No-op without
// the member. Detach is the generated detach_behaviors (or this with nullptr at teardown).
template<class Component> void lend_focus_manager_of(Component& component, InputRouter& router) {
    if constexpr (requires { component.set_focus_manager(&router.focus_manager()); }) {
        component.set_focus_manager(&router.focus_manager());
    }
}

template<class Component> void refresh_behaviors_of(Component& component) {
    if constexpr (requires { component.refresh_behaviors(); }) {
        component.refresh_behaviors();
    }
}

// Drive every deadline once per frame with the runtime clock (issue #1376). A component with no
// behaviors, or whose behaviors have no deadline, never declares the member, so this is a no-op.
template<class Component> void tick_behaviors_of(Component& component, double now_s) {
    if constexpr (requires { component.tick_behaviors(now_s); }) {
        component.tick_behaviors(now_s);
    }
}

template<class Component> void detach_behaviors_of(Component& component) {
    if constexpr (requires { component.detach_behaviors(); }) {
        component.detach_behaviors();
    }
}

// True when a handler ran. A component with no callback option never has the member.
template<class Component>
bool dispatch_behavior_accelerator_of(Component& component, std::uint32_t fired) {
    if constexpr (requires { component.dispatch_behavior_accelerator(fired); }) {
        return component.dispatch_behavior_accelerator(fired);
    } else {
        return false;
    }
}

} // namespace tessera::ui
