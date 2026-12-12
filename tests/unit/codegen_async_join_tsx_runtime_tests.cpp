// SPDX-License-Identifier: MIT
//
// `Promise.all` / `race` / `allSettled` from TSX, end to end (ADR-124 slice 6, issue #1571).
// `<Name>.g.hpp` are generated at build time (codegen_async_join_tsx_emit) from components whose
// handler joins service calls. This test mounts them over a `TestApp` (manual clock, queues and
// timers) with an `AsyncEffectHost` and a fake `Remote` whose latency is `0.2 s * id`, and checks
// the ADR's promises: the tuple destructured into locals (in an async handler and in a `.then`), a
// failing child reaches the error route, a `race` resolves with the winner and cancels the losers,
// `allSettled` turns a failure into a value (no error route needed), unmount cancels every child,
// and the whole join is one step of one run.

#include "Fan.hpp"
#include "FanChain.hpp"
#include "FanFail.hpp"
#include "Racer.hpp"
#include "Settler.hpp"
#include "demo/async_remote.hpp"
#include "tessera/appfw/async_effect_host.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/appfw/task_scope.hpp"
#include "tessera/runtime/task_time.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/test_app.hpp"

#include <stdexcept>
#include <string>
#include <string_view>

namespace {

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void check_text(const std::string& actual, std::string_view expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << " (expected \"" << expected
                                << "\", got \"" << actual << "\")\n";
        ++failures;
    }
}

// A request takes `0.2 s * id` of simulated time on the child's own context, so a cancelled child
// ends with its token. `load(3)` fails after its delay. `finished` counts the requests that ran to
// their end.
class FakeRemote final : public demo::Remote {
public:
    tessera::runtime::Task<std::string> load(tessera::runtime::TaskContext context,
                                             std::int64_t id) override {
        ++loads;
        const auto slept = co_await tessera::runtime::delay(context, 0.2 * static_cast<double>(id));
        if (!slept) {
            co_return std::string();
        }
        if (id == 3) {
            throw std::runtime_error("boom");
        }
        ++finished;
        co_return "item-" + std::to_string(id);
    }
    tessera::runtime::Task<std::int64_t> count(tessera::runtime::TaskContext context,
                                               std::string text) override {
        ++counts;
        const auto slept = co_await tessera::runtime::delay(context, 0.2);
        if (!slept) {
            co_return 0;
        }
        ++finished;
        co_return static_cast<std::int64_t>(text.size());
    }
    tessera::runtime::Task<std::string> save(tessera::runtime::TaskContext context,
                                             std::int64_t id) override {
        (void)context;
        (void)id;
        co_return std::string();
    }
    int loads = 0;
    int counts = 0;
    int finished = 0;
};

struct Rig {
    tessera::testing::TestApp app;
    tessera::appfw::TaskScope scope{app.clock(), app.completions()};
    tessera::appfw::AsyncEffectHost host{scope, app.clock(), app.timers(), app.completions()};
    FakeRemote remote;

    Rig() {
        check(app.provide<tessera::appfw::AsyncEffectHost>(host).has_value(), "host provided");
        check(app.provide<demo::Remote>(remote).has_value(), "remote provided");
        check(app.prepare().has_value(), "the registry freezes");
    }
    template<typename Component> void mount(Component& component) {
        app.mount(component, *app.services());
    }
    // Lets simulated time pass in small steps so each continuation runs at its own tick.
    void settle(double seconds) {
        for (double elapsed = 0.0; elapsed < seconds; elapsed += 0.1) {
            app.advance(0.1);
        }
    }
};

std::string text_at(const tessera::ui::Node& root, std::size_t index) {
    const tessera::ui::Node& view = *root.children().front();
    const auto& children = view.children();
    if (index >= children.size() || !children[index]->paint_data().has_value()) {
        return "<none>";
    }
    return children[index]->paint_data()->text;
}

void click(tessera::ui::Node& root) {
    tessera::ui::Event event;
    event.type = tessera::ui::EventType::Click;
    check(root.children().front()->run_event_bindings(event) == 1,
          "the View has the generated click binding");
}

// Mounts `Component`, clicks once and lets `seconds` of simulated time pass.
template<typename Component> void run_click(Rig& rig, Component& component, double seconds) {
    rig.mount(component);
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 0), "idle", "nothing runs before the click");
    click(rig.app.root());
    rig.app.pump_ticks(1);
    rig.settle(seconds);
}

void check_fan_values(Rig& rig) {
    check_text(text_at(rig.app.root(), 0), "item-1", "the first tuple member is the load");
    check_text(text_at(rig.app.root(), 1), "4", "the second member is the count: both were bound");
    check_text(text_at(rig.app.root(), 2), "1", "the finally ran once, after the join");
    check(rig.remote.loads == 1 && rig.remote.counts == 1, "each child started once");
    check(rig.host.failures() == 0, "no failure was reported");
    check(rig.scope.live() == 0 && rig.app.timers().size() == 0,
          "the run retired, nothing stays scheduled");
}

void test_all_destructured_in_an_async_handler() {
    Rig rig;
    demo::Fan fan;
    rig.mount(fan);
    rig.app.pump_ticks(1);
    click(rig.app.root());
    check(rig.remote.loads == 0, "the handler returned before any child started");
    rig.app.pump_ticks(1);
    check(rig.remote.loads == 1 && rig.remote.counts == 1,
          "both children started together at the next drain");
    rig.settle(0.45);
    check_fan_values(rig);
    fan.unmount();
}

void test_all_destructured_in_a_then() {
    Rig rig;
    demo::FanChain chain;
    run_click(rig, chain, 0.45);
    check_fan_values(rig);
    chain.unmount();
}

void test_a_failing_child_reaches_the_error_route() {
    Rig rig;
    demo::FanFail fail;
    run_click(rig, fail, 0.9);
    check_text(text_at(rig.app.root(), 0), "failed", "the join rejected into the catch");
    check_text(text_at(rig.app.root(), 1), "0", "no member was bound");
    check_text(text_at(rig.app.root(), 2), "1", "the finally ran");
    check(rig.host.failures() == 0, "a routed error is not a host failure");
    check(rig.scope.live() == 0, "the run retired");
    fail.unmount();
}

void test_race_resolves_with_the_winner_and_cancels_the_losers() {
    Rig rig;
    demo::Racer racer;
    run_click(rig, racer, 1.2);
    check_text(text_at(rig.app.root(), 0), "item-1", "the faster child won");
    check(rig.remote.loads == 2, "both children started");
    check(rig.remote.finished == 1, "the loser was cancelled before it finished");
    check(rig.host.failures() == 0, "a cancelled loser is not a failure");
    check(rig.scope.live() == 0 && rig.app.timers().size() == 0, "nothing is left running");
    racer.unmount();
}

void test_all_settled_turns_a_failure_into_a_value() {
    Rig rig;
    demo::Settler settler;
    run_click(rig, settler, 0.9);
    check_text(text_at(rig.app.root(), 0), "boom", "a.error carries the failed child's text");
    check_text(text_at(rig.app.root(), 1), "1", "b.ok held for the succeeding child");
    check_text(text_at(rig.app.root(), 2), "1", "the statement after the join ran");
    check(rig.host.failures() == 0, "allSettled needs no error route and reports no failure");
    settler.unmount();
}

void test_unmount_cancels_every_child() {
    Rig rig;
    demo::Fan fan;
    rig.mount(fan);
    rig.app.pump_ticks(1);
    click(rig.app.root());
    rig.app.pump_ticks(1);
    rig.app.advance(0.1);
    fan.unmount();
    rig.settle(1.5);
    check(rig.remote.finished == 0, "no child ran to its end after unmount");
    check(rig.scope.live() == 0 && rig.app.timers().size() == 0,
          "nothing is left live or scheduled");
}

} // namespace

int main() {
    test_all_destructured_in_an_async_handler();
    test_all_destructured_in_a_then();
    test_a_failing_child_reaches_the_error_route();
    test_race_resolves_with_the_winner_and_cancels_the_losers();
    test_all_settled_turns_a_failure_into_a_value();
    test_unmount_cancels_every_child();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen async join tsx runtime tests passed\n";
    return 0;
}
