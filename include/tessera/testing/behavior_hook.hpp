// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/behavior_forward.hpp"

#include <cstdint>

namespace tessera::testing {

// The behavior seam of one mounted component, type-erased because `TestApp::mount` is a template:
// what the host's input hook, post-layout tick and window notices call on it.
struct BehaviorHook {
    void* component;
    void (*refresh)(void*);
    bool (*dispatch)(void*, std::uint32_t);
    void (*tick)(void*, double);
};

template<typename Component> [[nodiscard]] BehaviorHook make_behavior_hook(Component& component) {
    return BehaviorHook{
        &component,
        [](void* target) { ui::refresh_behaviors_of(*static_cast<Component*>(target)); },
        [](void* target, std::uint32_t fired) {
            return ui::dispatch_behavior_accelerator_of(*static_cast<Component*>(target), fired);
        },
        [](void* target, double now_s) {
            ui::tick_behaviors_of(*static_cast<Component*>(target), now_s);
        }};
}

} // namespace tessera::testing
