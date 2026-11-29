// SPDX-License-Identifier: MIT

// The owner side of the behavior seam (issue #1183, behavior-hooks-v1.md section 9).
//
// A generated component that uses a behavior hook (`usePressFeedback`, `useHotkeys`, ...) is inert
// until its owner attaches it to the window's input router, refreshes it after every input dispatch
// and detaches it before the tree goes away. `bind_behaviors` is that whole protocol in one RAII
// object, so a host cannot forget a step:
//
//   tessera::app::WindowHost host(root, sheet, options, &scheduler);
//   auto behaviors = tessera::app::bind_behaviors(host, app);   // after app.build(root)
//   host.run(frames);
//
// It attaches the component (and every child, through `behavior_forward.hpp`), installs the
// window's input hook so each pump refreshes the outputs and runs the `useHotkeys` callbacks of the
// accelerators that fired, and on destruction clears the hook and detaches. A component with no
// behaviors anywhere costs one no-op hook call per pump. Declare it after the component and the
// window host so it is destroyed first.

#pragma once

#include "tessera/app/window.hpp"
#include "tessera/ui/scene/behavior_forward.hpp"

#include <cstdint>
#include <span>

namespace tessera::app {

template<class Component> class BehaviorBinding {
public:
    BehaviorBinding(WindowHost& host, Component& component)
        : host_(&host),
          component_(&component) {
        ui::attach_behaviors_of(component, host.input_router());
        host.set_input_hook(&BehaviorBinding::on_input, this);
    }

    ~BehaviorBinding() {
        host_->set_input_hook(nullptr);
        ui::detach_behaviors_of(*component_);
    }

    BehaviorBinding(const BehaviorBinding&) = delete;
    BehaviorBinding& operator=(const BehaviorBinding&) = delete;
    BehaviorBinding(BehaviorBinding&&) = delete;
    BehaviorBinding& operator=(BehaviorBinding&&) = delete;

private:
    static void on_input(void* user, ui::InputRouter& /*router*/,
                         std::span<const ui::BindingId> fired) {
        auto& self = *static_cast<BehaviorBinding*>(user);
        // Callbacks first, in dispatch order, then one refresh: a handler may change state that an
        // option reads, and the refresh recomputes the outputs from the scene's final state.
        for (const ui::BindingId id : fired) {
            (void)ui::dispatch_behavior_accelerator_of(*self.component_, id);
        }
        ui::refresh_behaviors_of(*self.component_);
    }

    WindowHost* host_;
    Component* component_;
};

template<class Component>
[[nodiscard]] BehaviorBinding<Component> bind_behaviors(WindowHost& host, Component& component) {
    return BehaviorBinding<Component>(host, component);
}

} // namespace tessera::app
