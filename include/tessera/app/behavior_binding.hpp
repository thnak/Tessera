// SPDX-License-Identifier: MIT

// The host-neutral half of the behavior seam (issues #1183, #1200, behavior-hooks-v1.md section 9).
//
// A generated component that uses a behavior hook (`usePressFeedback`, `useHotkeys`, ...) is inert
// until its owner attaches it to the input router, refreshes it after every input dispatch and
// detaches it before the tree goes away. `HostBehaviorBinding` is that whole protocol in one RAII
// object, so a host cannot forget a step. It works with any host that exposes
//
//   ui::InputRouter& input_router();
//   void set_input_hook(void (*)(void*, ui::InputRouter&, std::span<const ui::BindingId>), void*);
//
// which is `WindowHost` (native, see `behavior_host.hpp`) and the Wasm `WebAppDriver`. It attaches
// the component (and every child, through `behavior_forward.hpp`), installs the host's input hook
// so each pump refreshes the outputs and runs the `useHotkeys` callbacks of the accelerators that
// fired, and on destruction clears the hook and detaches. Declare it after the component and the
// host so it is destroyed first.

#pragma once

#include "tessera/ui/input/key_bindings.hpp"
#include "tessera/ui/scene/behavior_forward.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"

#include <cstdint>
#include <span>

namespace tessera::app {

template<class Component, class Host> class HostBehaviorBinding {
public:
    HostBehaviorBinding(Host& host, Component& component)
        : host_(&host),
          component_(&component) {
        ui::attach_behaviors_of(component, host.input_router());
        host.set_input_hook(&HostBehaviorBinding::on_input, this);
        host.set_frame_tick_hook(&HostBehaviorBinding::on_frame_tick, this);
    }

    ~HostBehaviorBinding() {
        host_->set_input_hook(nullptr, nullptr);
        host_->set_frame_tick_hook(nullptr, nullptr);
        ui::detach_behaviors_of(*component_);
    }

    HostBehaviorBinding(const HostBehaviorBinding&) = delete;
    HostBehaviorBinding& operator=(const HostBehaviorBinding&) = delete;
    HostBehaviorBinding(HostBehaviorBinding&&) = delete;
    HostBehaviorBinding& operator=(HostBehaviorBinding&&) = delete;

private:
    static void on_input(void* user, ui::InputRouter& /*router*/,
                         std::span<const ui::BindingId> fired) {
        auto& self = *static_cast<HostBehaviorBinding*>(user);
        // Callbacks first, in dispatch order, then one refresh: a handler may change state that an
        // option reads, and the refresh recomputes the outputs from the scene's final state.
        for (const ui::BindingId id : fired) {
            (void)ui::dispatch_behavior_accelerator_of(*self.component_, id);
        }
        ui::refresh_behaviors_of(*self.component_);
    }

    // Called by the host once per frame with its runtime clock (issue #1376): a behavior whose
    // output expires (a Toast timer, the clipboard "Copied" reset) advances here. No-op for a
    // component whose behaviors have no deadline.
    static void on_frame_tick(void* user, double now_s) {
        ui::tick_behaviors_of(*static_cast<HostBehaviorBinding*>(user)->component_, now_s);
    }

    Host* host_;
    Component* component_;
};

} // namespace tessera::app
