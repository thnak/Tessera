// SPDX-License-Identifier: MIT
//
// `startViewTransition` from TSX, end to end (ADR-151). `Fader.g.hpp` is generated at build time
// (codegen_view_transition_tsx_emit); this test mounts it against a recording
// `ViewTransitionHost` and checks that the handler hands the host the update and the options the
// TSX wrote, that without a host the update still runs once, and that an update still queued when
// the component is unmounted or destroyed never touches it.

#include "Fader.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/appfw/view_transition_host.hpp"
#include "tessera/testing/err_stream.hpp"

#include <functional>
#include <memory>
#include <string_view>
#include <utility>

namespace {

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

// Keeps the update instead of running it, so the test decides when the "tick boundary" happens.
class DeferringHost final : public tessera::appfw::ViewTransitionHost {
public:
    void start(std::function<void()> update,
               const tessera::ui::animation::ViewTransitionSpec& spec) override {
        pending = std::move(update);
        last = spec;
        ++starts;
    }
    std::function<void()> pending;
    tessera::ui::animation::ViewTransitionSpec last;
    unsigned starts = 0;
};

bool click(tessera::ui::Node& root) {
    tessera::ui::Event event;
    event.type = tessera::ui::EventType::Click;
    return !root.children().empty() && root.children()[0]->run_event_bindings(event) == 1;
}

void test_requirement_is_declared() {
    const auto required = demo::Fader::required_services();
    check(required.size() == 1 && required[0].id == tessera::appfw::ViewTransitionHost::kServiceId,
          "the component requires the ViewTransitionHost");
}

void test_host_receives_update_and_options() {
    DeferringHost host;
    tessera::appfw::ServiceContext services;
    check(services.provide<tessera::appfw::ViewTransitionHost>(host).has_value(),
          "the host is provided");
    check(services.freeze().has_value(), "the registry freezes");

    demo::Fader fader;
    tessera::ui::Node root(900);
    fader.build(root);
    fader.mount(services);
    check(click(root), "the View has the generated click binding");
    check(host.starts == 1, "the click started one transition");
    check(fader.count() == 0, "the update has not run: the host owns the timing");
    check(host.last.duration_ms > 319.0F && host.last.duration_ms < 321.0F,
          "the slow duration token is 320 ms");
    host.pending();
    check(fader.count() == 1, "running the update applies the state change");
}

void test_immediate_host_runs_the_update_once() {
    tessera::appfw::ImmediateViewTransitionHost host;
    tessera::appfw::ServiceContext services;
    check(services.provide<tessera::appfw::ViewTransitionHost>(host).has_value(), "provided");
    check(services.freeze().has_value(), "frozen");
    demo::Fader fader;
    tessera::ui::Node root(900);
    fader.build(root);
    fader.mount(services);
    check(click(root), "click handled");
    check(host.starts() == 1 && fader.count() == 1, "the update ran exactly once");
}

void test_without_a_host_the_update_runs_inline() {
    demo::Fader fader;
    tessera::ui::Node root(900);
    fader.build(root);
    check(click(root), "click handled");
    check(fader.count() == 1, "with no host the update runs at once");
}

// A mounted component with one transition queued at the host, and its registry.
struct Queued {
    DeferringHost host;
    tessera::appfw::ServiceContext services;
    tessera::ui::Node root{900};
    std::unique_ptr<demo::Fader> fader = std::make_unique<demo::Fader>();

    Queued() {
        check(services.provide<tessera::appfw::ViewTransitionHost>(host).has_value(), "provided");
        check(services.freeze().has_value(), "frozen");
        fader->build(root);
        fader->mount(services);
        check(click(root) && host.pending != nullptr, "the click queued an update");
    }
};

// The host keeps the update until a tick boundary; the component may leave before it.
void test_unmount_cancels_a_queued_update() {
    Queued queued;
    queued.fader->unmount();
    queued.host.pending();
    check(queued.fader->count() == 0, "an unmounted component's update does not run");

    queued.fader->mount(queued.services);
    check(click(queued.root), "the remounted component handles a click");
    queued.host.pending();
    check(queued.fader->count() == 1, "a transition started after the remount applies");
}

void test_a_destroyed_component_is_not_touched() {
    Queued queued;
    while (!queued.root.children().empty()) {
        (void)queued.root.remove_child(*queued.root.children().front());
    }
    queued.fader.reset(); // without unmount(): the scope's destructor is the guard
    queued.host.pending();
    check(queued.host.starts == 1, "the update of a destroyed component is a no-op");
}

void test_the_scope_guards_by_owner() {
    tessera::appfw::ViewTransitionScope scope;
    int runs = 0;
    const std::function<void()> first = scope.guard([&runs] { ++runs; });
    first();
    check(runs == 1, "a live scope runs its update");
    const tessera::appfw::ViewTransitionScope copy(scope);
    scope.cancel();
    first();
    check(runs == 1, "a cancelled scope drops it, and a copy does not keep it alive");
    scope.guard([&runs] { ++runs; })();
    check(runs == 2, "the scope is usable again after cancel()");
    std::function<void()> orphan;
    {
        tessera::appfw::ViewTransitionScope inner;
        orphan = inner.guard([&runs] { ++runs; });
    }
    orphan();
    check(runs == 2, "a destroyed scope drops its updates");
}

} // namespace

int main() {
    test_requirement_is_declared();
    test_host_receives_update_and_options();
    test_immediate_host_runs_the_update_once();
    test_without_a_host_the_update_runs_inline();
    test_unmount_cancels_a_queued_update();
    test_a_destroyed_component_is_not_touched();
    test_the_scope_guards_by_owner();
    return failures == 0 ? 0 : 1;
}
