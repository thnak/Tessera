// SPDX-License-Identifier: MIT

// ADR-139 / element-transitions-v1 section 4.2 (navigation-v1 section 7): Navigator push, pop and
// replace publish a route-transition hook by default; the stack-level `sharedElements={false}`
// config and per-route `shared_elements = false` opt out of shared pairing, while the route change
// itself still happens.

#include "appfw_navigation_test_support.hpp"

#include <string>
#include <utility>
#include <vector>

namespace nav_test {
namespace {

using tessera::appfw::NavTransitionKind;

struct TransitionLog {
    struct Event {
        std::string from;
        std::string to;
        NavTransitionKind kind = NavTransitionKind::Other;
        bool shared = false;
    };
    std::vector<Event> events;

    static void on_transition(void* context, const NavEntry* from, const NavEntry& to,
                              NavTransitionKind kind, bool shared) {
        auto* self = static_cast<TransitionLog*>(context);
        Event event;
        event.from = from != nullptr ? from->route_id : std::string("<null>");
        event.to = to.route_id;
        event.kind = kind;
        event.shared = shared;
        self->events.push_back(std::move(event));
    }
    void install(NavController& controller) {
        controller.set_transition_hook(&on_transition, this);
    }
};

void push_pop_replace_trigger_transitions_by_default() {
    Harness harness;
    TransitionLog log;
    log.install(harness.controller);

    // The first commit establishes the baseline: no transition from an unknown screen.
    expect(*harness.controller.push("/") == PushOutcome::Committed, "root push commits");
    expect(harness.controller.commit(), "baseline commit publishes");
    harness.scheduler.flush();
    expect(log.events.empty(), "the baseline commit has no outgoing screen");

    expect(*harness.controller.push("/orders") == PushOutcome::Committed, "push commits");
    expect(harness.controller.commit(), "push commit publishes");
    expect(log.events.size() == 1, "push triggers one transition hook");
    if (!log.events.empty()) {
        expect(log.events[0].from == "home" && log.events[0].to == "orders",
               "push hook names from and to");
        expect(log.events[0].kind == NavTransitionKind::Push, "kind is push");
        expect(log.events[0].shared, "shared elements are enabled by default");
    }
    expect(harness.controller.last_transition_kind() == NavTransitionKind::Push,
           "last_transition_kind records push");

    expect(harness.controller.replace("/settings").has_value(), "replace commits");
    expect(harness.controller.commit(), "replace commit publishes");
    expect(log.events.size() == 2 && log.events[1].kind == NavTransitionKind::Replace &&
               log.events[1].from == "orders" && log.events[1].to == "settings",
           "replace triggers a replace transition");

    const auto back = harness.controller.back();
    expect(back.outcome == BackOutcome::Popped, "back pops");
    harness.controller.commit();
    expect(log.events.size() == 3 && log.events[2].kind == NavTransitionKind::Pop &&
               log.events[2].from == "settings" && log.events[2].to == "home",
           "back triggers a pop transition");
    expect(harness.controller.last_transition_kind() == NavTransitionKind::Pop,
           "last_transition_kind records pop");

    // A duplicate no-op commits nothing and triggers nothing.
    (void)harness.controller.push("/");
    expect(!harness.controller.commit(), "duplicate push changes nothing");
    expect(log.events.size() == 3, "no transition for a no-op commit");
}

void stack_and_route_opt_outs() {
    RouteTableConfig config = spec_config();
    RouteDef pinned;
    pinned.id = "pinned";
    pinned.path = "/pinned";
    pinned.shared_elements = false;
    config.routes.push_back(pinned);

    {
        Harness harness(config);
        TransitionLog log;
        log.install(harness.controller);
        (void)harness.controller.push("/");
        harness.controller.commit(); // baseline
        (void)harness.controller.push("/pinned");
        harness.controller.commit();
        expect(log.events.size() == 1 && log.events[0].to == "pinned" && !log.events[0].shared,
               "a route with sharedElements=false turns shared pairing off on entry");
        (void)harness.controller.push("/orders");
        harness.controller.commit();
        expect(log.events.size() == 2 && log.events[1].from == "pinned" &&
                   log.events[1].to == "orders" && !log.events[1].shared,
               "the opt-out applies when leaving the route too");
        (void)harness.controller.push("/settings");
        harness.controller.commit();
        expect(log.events.size() == 3 && log.events[2].shared,
               "routes that both allow it pair again");

        // reset_to is not push/pop/replace and does not animate.
        expect(harness.controller.reset_to("/").has_value(), "reset_to commits");
        expect(harness.controller.commit(), "reset_to publishes");
        expect(log.events.size() == 3, "reset_to triggers no route transition");
    }

    {
        NavControllerConfig stack_config;
        stack_config.shared_elements = false;
        Harness harness(spec_config(), stack_config);
        TransitionLog log;
        log.install(harness.controller);
        (void)harness.controller.push("/");
        harness.controller.commit();
        (void)harness.controller.push("/orders");
        harness.controller.commit();
        expect(log.events.size() == 1 && log.events[0].to == "orders" &&
                   log.events[0].kind == NavTransitionKind::Push && !log.events[0].shared,
               "stack shared_elements=false still transitions but without sharing");
    }
}

} // namespace

int run_transition_tests() {
    push_pop_replace_trigger_transitions_by_default();
    stack_and_route_opt_outs();
    return g_failures;
}

} // namespace nav_test
