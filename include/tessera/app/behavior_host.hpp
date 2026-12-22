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
// The protocol itself lives in behavior_binding.hpp. Declare the binding after the component and
// the window host so it is destroyed first.

#pragma once

#include "tessera/app/behavior_binding.hpp"
#include "tessera/app/window.hpp"

namespace tessera::app {

// The window driver's binding: `HostBehaviorBinding` over a `WindowHost`. The web driver has its
// own `bind_behaviors` overload in `web_driver.hpp`.
template<class Component>
class BehaviorBinding : public HostBehaviorBinding<Component, WindowHost> {
public:
    BehaviorBinding(WindowHost& host, Component& component, ui::media::MediaHost* media = nullptr)
        : HostBehaviorBinding<Component, WindowHost>(host, component, media) {}
};

template<class Component>
[[nodiscard]] BehaviorBinding<Component> bind_behaviors(WindowHost& host, Component& component,
                                                        ui::media::MediaHost* media = nullptr) {
    return BehaviorBinding<Component>(host, component, media);
}

} // namespace tessera::app
