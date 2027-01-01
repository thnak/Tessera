// SPDX-License-Identifier: MIT
//
// The router shim's service (docs/specs/router-shim-v1.md, issue #549): what `navigate(...)` of a
// ported react-router component does once it has lowered to `RouterService`. Route match, params,
// back, a refused path and a deep link are asserted through the service over the real
// `NavController`, so the shim promises nothing the controller does not already do.

#include "appfw_navigation_test_support.hpp"
#include "tessera/appfw/router_service.hpp"
#include "tessera/appfw/view_transition_host.hpp"

#include <functional>

namespace nav_test {
namespace {

using tessera::appfw::NavRouterService;
using tessera::appfw::RouterService;

void push_matches_a_route_and_carries_its_params() {
    Harness harness;
    NavRouterService router(harness.controller, harness.scheduler);
    RouterService& service = router;
    service.push("/orders/42");
    expect(service.last_error() == NavigationErrorCode::None, "a known path is accepted");
    const NavEntry* active = harness.controller.active();
    expect(active != nullptr && active->route_id == "orders.detail", "the route matched");
    const auto* id = active == nullptr ? nullptr : tessera::appfw::find_param(active->params, "id");
    expect(id != nullptr && *id == "42", "the :id param reached the entry");
}

void a_refused_path_is_recorded_and_changes_nothing() {
    Harness harness;
    NavRouterService router(harness.controller, harness.scheduler);
    router.push("/orders");
    const std::size_t depth = harness.controller.depth();
    router.push("/orders/not-a-number");
    expect(router.last_error() != NavigationErrorCode::None, "an invalid param is refused");
    expect(harness.controller.depth() == depth, "the stack is untouched by a refusal");
    router.push("/settings");
    expect(router.last_error() == NavigationErrorCode::None, "the next accepted request clears it");
}

void replace_does_not_grow_history() {
    Harness harness;
    NavRouterService router(harness.controller, harness.scheduler);
    router.push("/orders");
    router.replace("/settings");
    expect(harness.controller.depth() == 1, "replace keeps the depth");
    expect(harness.controller.active()->route_id == "settings", "and swaps the active route");
}

void back_is_navigate_minus_one() {
    Harness harness;
    NavRouterService router(harness.controller, harness.scheduler);
    router.push("/orders");
    router.push("/settings");
    router.back();
    expect(harness.controller.active()->route_id == "orders", "back pops to the previous entry");
    router.back();
    router.back();
    expect(router.last_error() == NavigationErrorCode::None, "back at the root is not an error");
}

void a_deep_link_lands_on_the_stack_the_service_navigates() {
    Harness harness;
    const auto installed = install_deep_link(harness.table, harness.controller, link_config(),
                                             "myapp://orders/7", ActivationSource::Url, true);
    expect(installed.has_value(), "the link installs");
    NavRouterService router(harness.controller, harness.scheduler);
    router.back();
    expect(harness.controller.active()->route_id == "home",
           "the service's back reaches the synthesized root");
    router.push("/orders/9");
    expect(harness.controller.active()->route_id == "orders.detail", "and navigates on from there");
}

void flush(Harness& harness) {
    (void)harness.controller.commit();
    (void)harness.scheduler.flush();
}

void location_observables_follow_the_published_route() {
    Harness harness;
    NavRouterService router(harness.controller, harness.scheduler);
    expect(router.pathname().get() == "/" && router.search().get().empty() &&
               router.hash().get().empty(),
           "before any request the location is the root, with no query or fragment");
    router.push("/orders/42");
    expect(router.pathname().get() == "/", "a request is not visible until the frame boundary");
    flush(harness);
    expect(router.pathname().get() == "/orders/42", "the :id param is written back into the path");
    router.push("/search");
    flush(harness);
    expect(router.pathname().get() == "/search", "an absent optional param drops its segment");
    router.replace("/search/books");
    flush(harness);
    expect(router.pathname().get() == "/search/books", "a present optional param is kept");
    router.back();
    flush(harness);
    expect(router.pathname().get() == "/orders/42", "back restores the previous location");
}

void the_pattern_observable_names_the_active_route() {
    Harness harness;
    NavRouterService router(harness.controller, harness.scheduler);
    expect(router.pattern().get().empty(), "no entry, no pattern: nothing is switched in");
    router.push("/orders/42");
    flush(harness);
    expect(router.pattern().get() == "/orders/:id",
           "the pattern keeps its params, so a Route path compares with the table's spelling");
    router.replace("/search/books");
    flush(harness);
    expect(router.pattern().get() == "/search/:scope?", "an optional segment keeps its spelling");
}

void a_location_observer_hears_one_change_per_frame() {
    Harness harness;
    NavRouterService router(harness.controller, harness.scheduler);
    int calls = 0;
    const auto subscription = router.pathname().subscribe(
        [](void* context, const std::string&) { ++*static_cast<int*>(context); }, &calls);
    router.push("/orders");
    router.push("/settings");
    flush(harness);
    expect(calls == 1 && router.pathname().get() == "/settings",
           "two requests in one frame notify once, with the final path");
}

void a_param_value_is_percent_encoded_in_the_path() {
    Harness harness;
    NavRouterService router(harness.controller, harness.scheduler);
    router.push("/search/a%20b");
    flush(harness);
    expect(router.pathname().get() == "/search/a%20b", "a decoded space is encoded again");
}

void param_observables_follow_the_active_route() {
    Harness harness;
    NavRouterService router(harness.controller, harness.scheduler);
    router.push("/orders/42");
    flush(harness);
    tessera::appfw::Observable<std::string>& id = router.param("id");
    expect(id.get() == "42", "a key first asked for after the route reads the current value");
    expect(&router.param("id") == &id, "the same key is the same observable");
    expect(router.param("nope").get().empty(), "a param the route lacks is empty");
    int calls = 0;
    const auto subscription = id.subscribe(
        [](void* context, const std::string&) { ++*static_cast<int*>(context); }, &calls);
    router.replace("/orders/43");
    flush(harness);
    expect(id.get() == "43" && calls == 1, "a new value notifies once at the frame boundary");
    router.push("/settings");
    flush(harness);
    expect(id.get().empty() && calls == 2, "a route without the param clears it");
    router.push("/search/books");
    flush(harness);
    expect(router.param("scope").get() == "books", "an optional param is read by its name");
}

void a_cold_deep_link_is_the_location_the_service_reports() {
    Harness harness;
    const auto installed = install_deep_link(harness.table, harness.controller, link_config(),
                                             "myapp://orders/7", ActivationSource::Url, true);
    expect(installed.has_value(), "the link installs");
    NavRouterService router(harness.controller, harness.scheduler);
    expect(router.pathname().get() == "/orders/7", "the service starts from the restored entry");
}

// A host that records what the router asks of it and runs nothing, so the test owns the timing.
class RecordingHost final : public tessera::appfw::ViewTransitionHost {
public:
    void start(std::function<void()> update,
               const tessera::ui::animation::ViewTransitionSpec& spec) override {
        (void)update;
        last = spec;
        ++starts;
    }
    tessera::ui::animation::ViewTransitionSpec last;
    int starts = 0;
};

void set_transition_runs_every_route_change_as_a_view_transition() {
    using tessera::ui::animation::ViewTransitionEffect;
    Harness harness;
    NavRouterService router(harness.controller, harness.scheduler);
    RecordingHost host;
    router.attach_view_transitions(&host);
    router.push("/orders");
    flush(harness);
    expect(host.starts == 0, "no transition before the Navigator sets a policy");
    router.set_transition("slide", 250, "linear", true);
    expect(router.transition_active(), "set_transition arms the policy");
    router.push("/settings");
    flush(harness);
    expect(host.starts == 1, "a push to another screen starts one transition");
    expect(host.last.effect == ViewTransitionEffect::Slide && host.last.duration_ms > 249.0F &&
               host.last.duration_ms < 251.0F,
           "with the Navigator's effect and duration");
    expect(host.last.shared_elements, "shared elements follow the Navigator");
    router.back();
    flush(harness);
    expect(host.starts == 2, "a pop starts one too");
    router.replace("/settings");
    flush(harness);
    expect(host.starts == 3, "and a replace");
    router.push("/settings");
    flush(harness);
    expect(host.starts == 3, "a push to the screen already shown starts none");
}

void the_navigator_can_turn_shared_elements_and_the_policy_off() {
    Harness harness;
    NavRouterService router(harness.controller, harness.scheduler);
    RecordingHost host;
    router.attach_view_transitions(&host);
    router.push("/settings");
    flush(harness);
    router.set_transition("crossfade", 200, "", false);
    router.push("/orders");
    flush(harness);
    expect(host.starts == 1 && !host.last.shared_elements,
           "sharedElements={false} reaches the transition spec");
    router.set_transition("none", 0, "", true);
    expect(!router.transition_active(), "effect none disarms the policy");
    router.push("/settings");
    flush(harness);
    expect(host.starts == 1, "and a later route change starts nothing");
}

void a_route_effect_overrides_the_navigator_both_ways() {
    using tessera::ui::animation::ViewTransitionEffect;
    Harness harness;
    NavRouterService router(harness.controller, harness.scheduler);
    RecordingHost host;
    router.attach_view_transitions(&host);
    router.push("/orders");
    flush(harness);
    router.set_transition("crossfade", 200, "", true);
    router.set_route_effect("/settings", "slide");
    router.push("/settings");
    flush(harness);
    expect(host.starts == 1 && host.last.effect == ViewTransitionEffect::Slide,
           "a push takes the effect of the route it opens");
    router.back();
    flush(harness);
    expect(host.starts == 2 && host.last.effect == ViewTransitionEffect::Slide,
           "a pop takes the effect of the route it leaves");
    router.replace("/settings");
    flush(harness);
    router.replace("/orders");
    flush(harness);
    expect(host.last.effect == ViewTransitionEffect::Crossfade,
           "a route with no effect of its own takes the Navigator's");
    router.set_route_effect("/settings", "none");
    const int before = host.starts;
    router.push("/settings");
    flush(harness);
    expect(host.starts == before, "effect none skips the animation");
}

void without_a_host_the_route_still_changes() {
    Harness harness;
    NavRouterService router(harness.controller, harness.scheduler);
    router.set_transition("circle-reveal", 320, "", true);
    router.push("/orders");
    expect(harness.controller.active() != nullptr &&
               harness.controller.active()->route_id == "orders",
           "a router with no transition host navigates without animating");
}

} // namespace
} // namespace nav_test

int main() {
    nav_test::set_transition_runs_every_route_change_as_a_view_transition();
    nav_test::the_navigator_can_turn_shared_elements_and_the_policy_off();
    nav_test::a_route_effect_overrides_the_navigator_both_ways();
    nav_test::without_a_host_the_route_still_changes();
    nav_test::location_observables_follow_the_published_route();
    nav_test::the_pattern_observable_names_the_active_route();
    nav_test::a_location_observer_hears_one_change_per_frame();
    nav_test::a_param_value_is_percent_encoded_in_the_path();
    nav_test::param_observables_follow_the_active_route();
    nav_test::a_cold_deep_link_is_the_location_the_service_reports();
    nav_test::push_matches_a_route_and_carries_its_params();
    nav_test::a_refused_path_is_recorded_and_changes_nothing();
    nav_test::replace_does_not_grow_history();
    nav_test::back_is_navigate_minus_one();
    nav_test::a_deep_link_lands_on_the_stack_the_service_navigates();
    return nav_test::g_failures;
}
