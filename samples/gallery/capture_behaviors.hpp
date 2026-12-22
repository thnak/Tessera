// SPDX-License-Identifier: MIT
//
// The behavior owner of a `--capture`/`--golden` run. A window binds a page's behavior hooks to its
// router and its committed layout (`bind_behaviors`); an offscreen capture has no window, so the
// pages whose components measure themselves (`useOverflow` in OverflowList and TopNav) get this
// stand-in and show the count a window would. Other pages are captured without behaviors, as
// before.

#pragma once

#include "LayoutPage.hpp"
#include "NavigationPage.hpp"
#include "tessera/app/behavior_binding.hpp"
#include "tessera/app/host.hpp"
#include "tessera/ui/input/key_bindings.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"

#include <span>
#include <type_traits>

namespace gallery {

template<typename Page>
inline constexpr bool kMeasuresItself =
    std::is_same_v<Page, LayoutPage> || std::is_same_v<Page, NavigationPage>;

// The host shape `HostBehaviorBinding` needs, over a capture's AppHost. No input reaches a capture
// and no frame clock runs behaviors, so those hooks are accepted and never called.
class CaptureBehaviorHost {
public:
    explicit CaptureBehaviorHost(tessera::app::AppHost& host)
        : host_(host) {}

    [[nodiscard]] tessera::ui::InputRouter& input_router() {
        return router_;
    }
    void set_input_hook(void (* /*hook*/)(void*, tessera::ui::InputRouter&,
                                          std::span<const tessera::ui::BindingId>),
                        void* /*user*/) {}
    void set_frame_tick_hook(void (* /*hook*/)(void*, double), void* /*user*/) {}
    [[nodiscard]] const tessera::ui::layout::LayoutReadModel& layout_read_model() const {
        return host_.layout_read_model();
    }
    void set_post_layout_hook(void (*hook)(void*), void* user) {
        host_.set_post_layout_hook(hook, user);
    }

private:
    tessera::app::AppHost& host_;
    tessera::ui::InputRouter router_;
};

// The stand-in and the binding over it, in the order they must die.
template<typename Page> struct CaptureBehaviors {
    CaptureBehaviors(tessera::app::AppHost& app_host, Page& page)
        : host(app_host),
          binding(host, page) {}

    CaptureBehaviorHost host;
    tessera::app::HostBehaviorBinding<Page, CaptureBehaviorHost> binding;
};

} // namespace gallery
