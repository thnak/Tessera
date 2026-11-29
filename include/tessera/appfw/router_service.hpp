// SPDX-License-Identifier: MIT
//
// `RouterService`: the service interface the `react-router-dom` shim lowers to
// (docs/specs/router-shim-v1.md, ADR-058 section 5 step 3, issue #549).
//
// A ported `const navigate = useNavigate(); navigate("/orders/42");` becomes
// `useService<RouterService>()` plus a handler-only call of `push`, so the TSX side needs no new
// IR kind: the call is the ordinary service call of ADR-050 section 3.1. The implementation is
// `NavRouterService`, a thin adaptor over `NavController`; an app or a test may register another
// (a recording fake, a guard that asks before leaving), which is why the interface is not the
// controller.
//
// Every request is fire-and-forget, as `navigate` is in react-router: the outcome is visible in the
// controller's published route at the next frame boundary, and a refused request (unknown path,
// full stack) is recorded as `last_error()` instead of thrown, because a handler has no way to
// catch and the shim never invents one.
#pragma once

#include "tessera/appfw/navigation_route.hpp"
#include "tessera/appfw/navigation_stack.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/service_id.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace tessera::appfw {

class RouterService {
public:
    static constexpr ServiceId kServiceId = service_id("tessera.router");

    virtual ~RouterService() = default;

    // `navigate(to)`: push the route `path` resolves to.
    virtual void push(std::string_view path) = 0;
    // `navigate(to, { replace: true })` and `<Navigate replace />`: history does not grow.
    virtual void replace(std::string_view path) = 0;
    // `navigate(-1)`: the controller's back, in its section 10.1 priority.
    virtual void back() = 0;
    // The most recent refusal, or `None`. Cleared by the next accepted request.
    [[nodiscard]] virtual NavigationErrorCode last_error() const noexcept = 0;

    // `useLocation()`: the three members a ported component destructures, as scalar observables the
    // TSX side reads with `useObservable` (a record could not bind to a hand-written C++ struct).
    // They follow the controller's published route, so they change at the frame boundary. `search`
    // and `hash` are always empty today: the route carries typed params, not a query or fragment.
    // Non-const, as every service observable is, because subscribing registers an observer.
    [[nodiscard]] virtual Observable<std::string>& pathname() noexcept = 0;
    [[nodiscard]] virtual Observable<std::string>& search() noexcept = 0;
    [[nodiscard]] virtual Observable<std::string>& hash() noexcept = 0;
    // `<Routes>`: the pattern of the active route (`/orders/:id`, the table's own spelling), which
    // a `<Route path>` of the TSX is compared with. Empty when the controller has no entry.
    [[nodiscard]] virtual Observable<std::string>& pattern() noexcept = 0;
    // `useParams()`: one string observable per param name (`param("id")`), the value of that param
    // on the active route, empty when the route has none. The observable is created on the first
    // call for a key (when a component attaches, never in a frame) and its address is stable for
    // the service's life. A keyed observable of the services manifest (`"keyed": true`).
    [[nodiscard]] virtual Observable<std::string>& param(std::string_view key) = 0;
};

// The default implementation over a window's controller, which must outlive it.
class NavRouterService final : public RouterService {
public:
    // `scheduler` is the window's, the one `controller` was built with: the location observables
    // attach a ticket to it.
    NavRouterService(NavController& controller, ui::UpdateScheduler& scheduler);

    void push(std::string_view path) override;
    void replace(std::string_view path) override;
    void back() override;
    [[nodiscard]] NavigationErrorCode last_error() const noexcept override {
        return last_error_;
    }
    [[nodiscard]] Observable<std::string>& pathname() noexcept override {
        return pathname_;
    }
    [[nodiscard]] Observable<std::string>& search() noexcept override {
        return search_;
    }
    [[nodiscard]] Observable<std::string>& hash() noexcept override {
        return hash_;
    }
    [[nodiscard]] Observable<std::string>& pattern() noexcept override {
        return pattern_;
    }
    [[nodiscard]] Observable<std::string>& param(std::string_view key) override;

private:
    static void on_route(void* context, const RouteSnapshot& snapshot);
    void publish(const NavEntry& entry);

    NavController* controller_;
    NavigationErrorCode last_error_ = NavigationErrorCode::None;
    Observable<std::string> pathname_;
    Observable<std::string> search_;
    Observable<std::string> hash_;
    Observable<std::string> pattern_;
    ui::UpdateScheduler* scheduler_;
    // Node-based and heap-owned so a cached `Observable&` survives later keys.
    std::map<std::string, std::unique_ptr<Observable<std::string>>, std::less<>> params_;
    Observable<RouteSnapshot>::Subscription route_subscription_;
};

} // namespace tessera::appfw
