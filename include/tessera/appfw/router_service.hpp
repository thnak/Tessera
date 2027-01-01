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
// invalid param, a held request) is recorded as `last_error()` instead of thrown, because a handler
// has no way to catch and the shim never invents one. A full stack is not a refusal: the push drops
// the oldest entry above the root (navigation-v1 section 2).
#pragma once

#include "tessera/appfw/application.hpp"
#include "tessera/appfw/navigation_route.hpp"
#include "tessera/appfw/navigation_stack.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/service_id.hpp"
#include "tessera/appfw/view_transition_host.hpp"

#include <expected>
#include <map>
#include <memory>
#include <set>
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
    // `navigate(1)`: re-enter what back left; a service without forward history ignores it.
    virtual void forward() {}
    // `useBlocker(when)` (ADR-105): while `when` is true a push, replace or back is held instead of
    // applied. `proceed()` applies the held request (`blocker.proceed()`), `reset_block()` drops it
    // (`blocker.reset()`). A held request is recorded as `last_error() == Blocked`.
    virtual void block(bool when) = 0;
    // The keyed form the shim lowers a blocker to, so two blockers (two forms on one screen, a
    // layout and a page) do not release each other: `set_block(key, when)` sets or clears the hold
    // named `key` (the shim uses `Component.binding`; an effect's cleanup cannot see the previous
    // render's condition, so each blocker owns a flag it sets and clears itself). The controller
    // blocks while `block(true)` is set or any keyed hold is.
    virtual void set_block(std::string_view key, bool when) = 0;
    // `<Navigator>` (ADR-152): the policy of the route transitions of this window. `effect` is
    // `none`, `crossfade`, `circle-reveal`, `wipe` or `slide`; `easing` is a CSS easing string,
    // empty for the default. Every push, pop and replace that changes the screen then runs as a
    // view transition of that effect (`shared_elements` pairs named elements across the two
    // screens). A service without a transition host (a fake, a headless harness) ignores it.
    virtual void set_transition(std::string_view effect, int duration_ms, std::string_view easing,
                                bool shared_elements) {
        (void)effect;
        (void)duration_ms;
        (void)easing;
        (void)shared_elements;
    }
    // `<Route effect>` (ADR-152): the effect of the transitions to the route with table pattern
    // `pattern`, and back out of it, in place of the Navigator's; `none` skips the animation. It
    // has no effect without a Navigator policy.
    virtual void set_route_effect(std::string_view pattern, std::string_view effect) {
        (void)pattern;
        (void)effect;
    }
    virtual void proceed() = 0;
    virtual void reset_block() = 0;
    // `useSearchParams()` (ADR-105): set one key of the active location's query in place (empty
    // value removes it); a refusal (too many or too long keys) is `last_error()`.
    virtual void set_query(std::string_view key, std::string_view value) = 0;
    // `setSearchParams({ a, b })`: two to four keys in one call (each as `set_query`; the later
    // pairs are still applied when an earlier one is refused, and `last_error()` is the first
    // refusal). A fixed arity because a service call has no variadic form.
    virtual void set_query2(std::string_view key1, std::string_view value1, std::string_view key2,
                            std::string_view value2) = 0;
    virtual void set_query3(std::string_view key1, std::string_view value1, std::string_view key2,
                            std::string_view value2, std::string_view key3,
                            std::string_view value3) = 0;
    virtual void set_query4(std::string_view key1, std::string_view value1, std::string_view key2,
                            std::string_view value2, std::string_view key3, std::string_view value3,
                            std::string_view key4,
                            std::string_view value4) = 0; // The most recent refusal, or `None`.
                                                          // Cleared by the next accepted request.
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
    // `blocker.state`: `"blocked"` while a request is held, else `"unblocked"` (react-router's two
    // states that matter; there is no `"proceeding"`, the controller applies at once).
    [[nodiscard]] virtual Observable<std::string>& block_state() noexcept = 0;
    // `searchParams.get(key)`: the value of a query key on the active location, empty when absent.
    // A keyed observable like `param`, created on first use at mount.
    [[nodiscard]] virtual Observable<std::string>& query(std::string_view key) = 0;
    // `useSearchParams<{ page: int }>()`: the same key read as an integer (0 when the key is
    // absent or not a decimal number that fits).
    [[nodiscard]] virtual Observable<int>& query_int(std::string_view key) = 0;
};

// The default implementation over a window's controller, which must outlive it.
//
// It is also the unload guard (ADR-105, the `beforeunload` equivalent): attach it with
// `Application::attach_observer(RouterService::kServiceId, router)` and a termination request is
// deferred (ADR-050 section 2) while a blocker is active, so the app asks instead of closing.
class NavRouterService final : public RouterService, public AppLifecycleObserver {
public:
    // `scheduler` is the window's, the one `controller` was built with: the location observables
    // attach a ticket to it.
    NavRouterService(NavController& controller, ui::UpdateScheduler& scheduler);

    void push(std::string_view path) override;
    void replace(std::string_view path) override;
    void back() override;
    void forward() override;
    void block(bool when) override;
    void set_block(std::string_view key, bool when) override;
    void proceed() override;
    void reset_block() override;
    // The host the transitions run on, normally the window's (ADR-151). Without one
    // `set_transition` records nothing and no route change animates.
    void attach_view_transitions(ViewTransitionHost* host) noexcept {
        transitions_ = host;
    }
    void set_transition(std::string_view effect, int duration_ms, std::string_view easing,
                        bool shared_elements) override;
    void set_route_effect(std::string_view pattern, std::string_view effect) override;
    [[nodiscard]] bool transition_active() const noexcept {
        return transition_active_;
    }
    void set_query(std::string_view key, std::string_view value) override;
    void set_query2(std::string_view key1, std::string_view value1, std::string_view key2,
                    std::string_view value2) override;
    void set_query3(std::string_view key1, std::string_view value1, std::string_view key2,
                    std::string_view value2, std::string_view key3,
                    std::string_view value3) override;
    void set_query4(std::string_view key1, std::string_view value1, std::string_view key2,
                    std::string_view value2, std::string_view key3, std::string_view value3,
                    std::string_view key4, std::string_view value4) override;
    // The unload guard: defer a termination request while a blocker is active.
    void on_app_state(AppState) override {}
    [[nodiscard]] TerminateVote on_terminate_requested() override {
        return controller_->blocking() ? TerminateVote::Defer : TerminateVote::Allow;
    }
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
    [[nodiscard]] Observable<std::string>& block_state() noexcept override {
        return block_state_;
    }
    [[nodiscard]] Observable<std::string>& query(std::string_view key) override;
    [[nodiscard]] Observable<int>& query_int(std::string_view key) override;

private:
    void apply_blocking() {
        controller_->set_blocking(manual_block_ || !block_keys_.empty());
    }

    static void on_route(void* context, const RouteSnapshot& snapshot);
    static void on_transition(void* context, const NavEntry* from, const NavEntry& to,
                              NavTransitionKind kind, bool shared_elements);
    void publish(const NavEntry& entry);
    void note(const std::expected<void, NavigationError>& result) noexcept;

    NavController* controller_;
    ViewTransitionHost* transitions_ = nullptr;
    ui::animation::ViewTransitionSpec transition_spec_;
    bool transition_active_ = false;
    std::map<std::string, std::string, std::less<>> route_effects_;
    bool manual_block_ = false;
    std::set<std::string, std::less<>> block_keys_;
    NavigationErrorCode last_error_ = NavigationErrorCode::None;
    Observable<std::string> pathname_;
    Observable<std::string> search_;
    Observable<std::string> hash_;
    Observable<std::string> pattern_;
    Observable<std::string> block_state_;
    ui::UpdateScheduler* scheduler_;
    // Node-based and heap-owned so a cached `Observable&` survives later keys.
    std::map<std::string, std::unique_ptr<Observable<std::string>>, std::less<>> params_;
    std::map<std::string, std::unique_ptr<Observable<std::string>>, std::less<>> queries_;
    std::map<std::string, std::unique_ptr<Observable<int>>, std::less<>> int_queries_;
    Observable<RouteSnapshot>::Subscription route_subscription_;
};

} // namespace tessera::appfw
