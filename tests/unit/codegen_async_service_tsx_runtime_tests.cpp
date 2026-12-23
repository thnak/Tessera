// SPDX-License-Identifier: MIT
//
// Awaiting a typed service call from TSX, end to end (issue #1524, ADR-104 decision 2).
// `Loader.g.hpp` and `Bare.g.hpp` are generated at build time from components whose
// `useAsyncEffect` awaits `Catalog.load` / `Catalog.ping` (async manifest methods) inside
// `try`/`catch`/`finally` (codegen_async_service_tsx_emit). This test mounts them over a
// `TestApp` (deterministic clock, queues and timers) with an `AsyncEffectHost` and a fake
// `Catalog`, and checks what the TSX promised: the awaited value reaches state only through a
// setter, a dependency change replaces the run and the replaced run never writes, a failed call
// reaches the `catch` as its text and the `finally` runs, an uncaught failure is a value for the
// host (counted, never thrown into the loop), unmount cancels the in-flight request, and nothing
// stays scheduled afterwards.

#include "Bare.hpp"
#include "Chained.hpp"
#include "Fallback.hpp"
#include "Loader.hpp"
#include "TaskLocal.hpp"
#include "demo/async_catalog.hpp"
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

// A catalog whose `load` takes 200 ms of simulated time on the run's own context, so a cancelled
// run's request ends with the run. Item 3 fails.
class FakeCatalog final : public demo::Catalog {
public:
    tessera::runtime::Task<std::string> load(tessera::runtime::TaskContext context,
                                             std::int64_t id) override {
        ++loads;
        const auto slept = co_await tessera::runtime::delay(context, 0.2);
        if (!slept) {
            co_return std::string();
        }
        if (id == 3) {
            throw std::runtime_error("boom");
        }
        co_return "item-" + std::to_string(id);
    }
    tessera::runtime::Task<void> ping(tessera::runtime::TaskContext context) override {
        (void)context;
        ++pings;
        co_return;
    }
    int loads = 0;
    int pings = 0;
};

struct Rig {
    tessera::testing::TestApp app;
    FakeCatalog catalog;

    Rig() {
        check(app.provide<demo::Catalog>(catalog).has_value(), "catalog provided");
        check(app.prepare().has_value(), "the registry freezes");
    }
    template<typename Component> void mount(Component& component) {
        app.mount(component, *app.services());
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

void test_requirements() {
    const auto required = demo::Loader::required_services();
    bool host = false;
    bool catalog = false;
    for (const auto& service : required) {
        host = host || service.id == tessera::appfw::AsyncEffectHost::kServiceId;
        catalog = catalog || service.id == demo::Catalog::kServiceId;
    }
    check(host && catalog, "the component requires the host and the typed service");
}

void test_value_flows_through_setters_and_finally_runs() {
    Rig rig;
    demo::Loader loader;
    rig.mount(loader);
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 1), "loading", "the first step runs when the queue drains");
    check_text(text_at(rig.app.root(), 0), "none", "the awaited value has not arrived");
    rig.app.advance(0.1);
    check_text(text_at(rig.app.root(), 0), "none", "the request holds until its deadline");
    rig.app.advance(0.2);
    check_text(text_at(rig.app.root(), 0), "item-1", "the awaited value reaches state by a setter");
    check_text(text_at(rig.app.root(), 1), "ok",
               "the next awaited call (void) ran, then the setter");
    check_text(text_at(rig.app.root(), 2), "2", "the finally body ran after the try");
    check(rig.catalog.pings == 1, "ping was awaited once");
    check(rig.app.async_effect_host().failures() == 0, "no failure was reported");
    check(rig.app.async_scope().live() == 0 && rig.app.timers().size() == 0,
          "the run retired, nothing stays scheduled");
    loader.unmount();
}

void test_dependency_change_replaces_the_run() {
    Rig rig;
    demo::Loader loader;
    rig.mount(loader);
    rig.app.pump_ticks(1);
    rig.app.advance(0.1); // the request for item 1 is in flight
    click(rig.app.root());
    loader.update();
    rig.app.pump_ticks(1);
    rig.app.advance(0.1);
    check_text(text_at(rig.app.root(), 0), "none",
               "the replaced run's request never reached a setter");
    rig.app.advance(0.2);
    check_text(text_at(rig.app.root(), 0), "item-2", "the new run proceeds on its own deadline");
    check(rig.catalog.loads == 2, "two requests were started");
    loader.unmount();
}

void test_a_failed_call_reaches_catch_and_finally() {
    Rig rig;
    demo::Loader loader;
    rig.mount(loader);
    rig.app.pump_ticks(1);
    rig.app.advance(0.3);
    click(rig.app.root()); // id 2
    loader.update();
    rig.app.pump_ticks(1);
    rig.app.advance(0.3);
    click(rig.app.root()); // id 3 fails
    loader.update();
    rig.app.pump_ticks(1);
    rig.app.advance(0.3);
    check_text(text_at(rig.app.root(), 1), "boom", "the catch variable is the error text");
    check_text(text_at(rig.app.root(), 0), "item-2", "a failed call leaves the previous value");
    check_text(text_at(rig.app.root(), 2), "2", "the finally ran after the catch");
    check(rig.app.async_effect_host().failures() == 0, "a caught error is not a host failure");
    loader.unmount();
}

void test_uncaught_failure_is_a_value_for_the_host() {
    Rig rig;
    demo::Bare bare;
    rig.mount(bare);
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 1), "9", "the finally of the try-without-catch ran");
    rig.app.advance(0.3);
    check_text(text_at(rig.app.root(), 0), "none", "the failed load wrote nothing");
    check(rig.app.async_effect_host().failures() == 1 &&
              rig.app.async_effect_host().last_failure() == "boom",
          "the uncaught error was reported to the host");
    check(rig.app.async_scope().failed() == 0, "and did not leave the task as an exception");
    bare.unmount();
}

void test_use_effect_spelling_and_on_error() {
    Rig rig;
    demo::Fallback fallback;
    rig.mount(fallback);
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 1), "loading",
               "the `useEffect` async-function form runs its first step");
    rig.app.advance(0.3);
    check_text(text_at(rig.app.root(), 0), "item-1", "the awaited value reaches state");
    check_text(text_at(rig.app.root(), 1), "ok", "the success status is set");
    click(rig.app.root()); // id 2
    fallback.update();
    rig.app.pump_ticks(1);
    rig.app.advance(0.3);
    click(rig.app.root()); // id 3 fails
    fallback.update();
    rig.app.pump_ticks(1);
    rig.app.advance(0.1);
    check_text(text_at(rig.app.root(), 1), "loading", "the failing run started");
    rig.app.advance(0.2);
    check_text(text_at(rig.app.root(), 1), "boom", "the onError callback receives the error text");
    check_text(text_at(rig.app.root(), 0), "item-2", "the failed call leaves the previous value");
    check(rig.app.async_effect_host().failures() == 0,
          "a caught onError failure is not reported to the host");
    fallback.unmount();
}

void test_task_local_starts_on_await_and_catches_failure() {
    Rig rig;
    demo::TaskLocal component;
    rig.mount(component);
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 1), "loading", "the effect runs and binds the lazy task");
    check_text(text_at(rig.app.root(), 0), "none", "the task has not resolved yet");
    rig.app.advance(0.1);
    rig.app.advance(0.2);
    check_text(text_at(rig.app.root(), 0), "item-1", "`await pending` returns the value");
    check_text(text_at(rig.app.root(), 1), "ok", "the task local path reaches the success state");
    click(rig.app.root()); // id 2
    component.update();
    rig.app.pump_ticks(1);
    rig.app.advance(0.3);
    check_text(text_at(rig.app.root(), 0), "item-2", "a second run awaits a new task local");
    click(rig.app.root()); // id 3 fails
    component.update();
    rig.app.pump_ticks(1);
    rig.app.advance(0.1);
    check_text(text_at(rig.app.root(), 1), "loading", "the failing run started");
    rig.app.advance(0.2);
    check_text(text_at(rig.app.root(), 1), "boom", "an awaited task failure reaches the catch");
    check_text(text_at(rig.app.root(), 0), "item-2", "the failed task left the last title");
    check(rig.app.async_effect_host().failures() == 0,
          "a caught task failure is not reported to the host");
    check(rig.catalog.loads == 3, "each bound task was awaited once");
    component.unmount();
}

void test_task_local_is_replaced_when_dependencies_change() {
    Rig rig;
    demo::TaskLocal component;
    rig.mount(component);
    rig.app.pump_ticks(1);
    rig.app.advance(0.1); // item 1 is in flight inside `await pending`
    click(rig.app.root());
    component.update();
    rig.app.pump_ticks(1);
    rig.app.advance(0.1);
    check_text(text_at(rig.app.root(), 0), "none", "the replaced task never reaches the setter");
    rig.app.advance(0.2);
    check_text(text_at(rig.app.root(), 0), "item-2", "the new run's task proceeds");
    check(rig.catalog.loads == 2, "two task locals were awaited");
    component.unmount();
}

// ADR-124 slice 5: a chain in the effect body is the same task as the `await` form.
void test_a_chain_in_an_effect_follows_the_effect_run() {
    Rig rig;
    demo::Chained component;
    rig.mount(component);
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 1), "loading", "the effect runs up to the chain's call");
    rig.app.advance(0.1); // item 1 is in flight
    click(rig.app.root());
    component.update();
    rig.app.pump_ticks(1);
    rig.app.advance(0.1);
    check_text(text_at(rig.app.root(), 0), "none", "the replaced chain never reaches its setter");
    rig.app.advance(0.2);
    check_text(text_at(rig.app.root(), 0), "item-2", "the `.then` steps receive the value");
    check_text(text_at(rig.app.root(), 1), "ok", "and run in order");
    click(rig.app.root()); // id 3 fails
    component.update();
    rig.app.pump_ticks(1);
    rig.app.advance(0.3);
    check_text(text_at(rig.app.root(), 1), "boom", "the `.catch` receives the error text");
    check(rig.app.async_effect_host().failures() == 0, "a caught chain failure is not reported");
    click(rig.app.root());
    component.update();
    rig.app.pump_ticks(1);
    component.unmount();
    rig.app.advance(5.0);
    check(rig.app.async_scope().live() == 0 && rig.app.timers().size() == 0,
          "unmount cancels the chain's request");
}

void test_unmount_cancels_the_request() {
    Rig rig;
    demo::Loader loader;
    rig.mount(loader);
    rig.app.pump_ticks(1);
    rig.app.advance(0.1);
    loader.unmount();
    rig.app.advance(5.0);
    check(rig.app.async_scope().live() == 0 && rig.app.timers().size() == 0,
          "nothing is left live or scheduled");
}

} // namespace

int main() {
    test_requirements();
    test_value_flows_through_setters_and_finally_runs();
    test_dependency_change_replaces_the_run();
    test_a_failed_call_reaches_catch_and_finally();
    test_uncaught_failure_is_a_value_for_the_host();
    test_use_effect_spelling_and_on_error();
    test_task_local_starts_on_await_and_catches_failure();
    test_task_local_is_replaced_when_dependencies_change();
    test_a_chain_in_an_effect_follows_the_effect_run();
    test_unmount_cancels_the_request();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen async service tsx runtime tests passed\n";
    return 0;
}
