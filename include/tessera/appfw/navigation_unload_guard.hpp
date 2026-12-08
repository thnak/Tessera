// SPDX-License-Identifier: MIT
//
// The unload guard of the router shim's `useBlocker` (ADR-105, issue #1528): the `beforeunload`
// equivalent. While a window's controller is blocking (a form with unsaved changes), the
// application's termination request is deferred (ADR-050 section 2) so the app can ask instead of
// closing. It is an ordinary `AppLifecycleObserver` the owner registers for the service that owns
// the controller, so the lifecycle service needs no new concept and no hook in the TSX.
#pragma once

#include "tessera/appfw/application.hpp"
#include "tessera/appfw/navigation_stack.hpp"

namespace tessera::appfw {

class NavUnloadGuard final : public AppLifecycleObserver {
public:
    // `controller` must outlive the guard.
    explicit NavUnloadGuard(const NavController& controller) noexcept
        : controller_(&controller) {}

    void on_app_state(AppState) override {}

    [[nodiscard]] TerminateVote on_terminate_requested() override {
        return controller_->blocking() ? TerminateVote::Defer : TerminateVote::Allow;
    }

private:
    const NavController* controller_;
};

} // namespace tessera::appfw
