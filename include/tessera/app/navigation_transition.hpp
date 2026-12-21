// SPDX-License-Identifier: MIT

#pragma once

// Navigator -> view-transition bridge (element-transitions-v1 section 4.2, issue #1811).
// `NavController::set_transition_hook` calls a raw function pointer at commit(); this adapter
// starts a host transition for every push/pop/replace and records the start in a host-observable
// way (the host controller's state/counter plus this bridge's counters). The TSX surface is
// `<Navigator>` (ADR-152), which `NavRouterService` implements on the window's
// `ViewTransitionHost`; this bridge serves an app that drives the controller from C++.

#include "tessera/appfw/navigation_stack.hpp"
#include "tessera/ui/animation/view_transition_spec.hpp"

#include <cstdint>
#include <string>

namespace tessera::app {

class AppHost;

class NavViewTransitionBridge {
public:
    explicit NavViewTransitionBridge(AppHost& host, ui::animation::ViewTransitionSpec spec = {});
    ~NavViewTransitionBridge();
    NavViewTransitionBridge(const NavViewTransitionBridge&) = delete;
    NavViewTransitionBridge& operator=(const NavViewTransitionBridge&) = delete;

    // Installs this bridge as the controller's transition hook; null/uninstall removes it.
    void install(appfw::NavController& controller);
    void uninstall(appfw::NavController& controller);

    // Starts the host transition for one committed route change. Exposed for direct tests.
    void on_transition(const appfw::NavEntry* from, const appfw::NavEntry& to,
                       appfw::NavTransitionKind kind, bool shared_elements);

    [[nodiscard]] std::uint64_t starts() const noexcept {
        return starts_;
    }
    [[nodiscard]] bool last_shared_elements() const noexcept {
        return last_shared_elements_;
    }
    [[nodiscard]] appfw::NavTransitionKind last_kind() const noexcept {
        return last_kind_;
    }
    [[nodiscard]] const std::string& last_from_route() const noexcept {
        return last_from_route_;
    }
    [[nodiscard]] const std::string& last_to_route() const noexcept {
        return last_to_route_;
    }

private:
    static void hook(void* context, const appfw::NavEntry* from, const appfw::NavEntry& to,
                     appfw::NavTransitionKind kind, bool shared_elements);

    AppHost* host_ = nullptr;
    ui::animation::ViewTransitionSpec spec_;
    std::uint64_t starts_ = 0;
    bool last_shared_elements_ = true;
    appfw::NavTransitionKind last_kind_ = appfw::NavTransitionKind::Other;
    std::string last_from_route_;
    std::string last_to_route_;
};

} // namespace tessera::app
