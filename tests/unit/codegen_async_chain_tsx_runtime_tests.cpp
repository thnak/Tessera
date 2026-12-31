// SPDX-License-Identifier: MIT
//
// Promise chains and async handlers from TSX, end to end (ADR-124, issue #1571). `Reader.g.hpp`,
// `Saver.g.hpp` and `Runner.g.hpp` are generated at build time (codegen_async_chain_tsx_emit) from
// components whose click handler is a `.then`/`.catch`/`.finally` chain or an `async` arrow. This
// test mounts them over a `TestApp` (manual clock, queues and timers) with an `AsyncEffectHost` and
// a fake `Remote`, and checks what the ADR promised: values reach state only through setters, a
// failing step reaches the `.catch` and the `.finally` runs, a replaced run of an idempotent method
// never writes (latest wins), a second start of a non-idempotent one is ignored and its result is
// delivered once, unmount cancels the in-flight request, a refused spawn is a counted `Budget`
// failure, and one segment's writes cause one update.

#include "Folder.hpp"
#include "Reader.hpp"
#include "Rows.hpp"
#include "Runner.hpp"
#include "Saver.hpp"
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

// Every request takes 200 ms of simulated time on the run's own context, so a cancelled run's
// request ends with the run. `load(3)` fails.
class FakeRemote final : public demo::Remote {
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
    tessera::runtime::Task<std::int64_t> count(tessera::runtime::TaskContext context,
                                               std::string text) override {
        ++counts;
        const auto slept = co_await tessera::runtime::delay(context, 0.2);
        if (!slept) {
            co_return 0;
        }
        co_return static_cast<std::int64_t>(text.size());
    }
    tessera::runtime::Task<std::string> save(tessera::runtime::TaskContext context,
                                             std::int64_t id) override {
        (void)id;
        ++saves;
        const auto slept = co_await tessera::runtime::delay(context, 0.2);
        if (!slept) {
            co_return std::string();
        }
        co_return "saved-" + std::to_string(saves);
    }
    int loads = 0;
    int counts = 0;
    int saves = 0;
};

struct Rig {
    tessera::testing::TestApp app;
    FakeRemote remote;

    Rig() {
        check(app.provide<demo::Remote>(remote).has_value(), "remote provided");
        check(app.prepare().has_value(), "the registry freezes");
    }
    template<typename Component> void mount(Component& component) {
        app.mount(component, *app.services());
    }
    // Lets simulated time pass in small steps so each step's continuation runs at its own tick.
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

void test_requirements() {
    const auto required = demo::Reader::required_services();
    bool host = false;
    bool remote = false;
    for (const auto& service : required) {
        host = host || service.id == tessera::appfw::AsyncEffectHost::kServiceId;
        remote = remote || service.id == demo::Remote::kServiceId;
    }
    check(host && remote, "the component requires the host and the typed service");
}

void test_chain_values_flow_through_setters() {
    Rig rig;
    demo::Reader reader;
    rig.mount(reader);
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 1), "idle", "nothing runs before the click");
    click(rig.app.root());
    check(rig.remote.loads == 0, "the handler returned before any step ran");
    rig.app.pump_ticks(1);
    check(rig.remote.loads == 1, "the first step is posted and starts at the next drain");
    check_text(text_at(rig.app.root(), 1), "idle", "the request holds until its deadline");
    rig.settle(0.45);
    check_text(text_at(rig.app.root(), 0), "6", "the second step received the first step's value");
    check_text(text_at(rig.app.root(), 1), "ok", "the last then wrote its setters");
    check_text(text_at(rig.app.root(), 2), "1", "the finally ran after the success route");
    check(rig.remote.counts == 1, "count was called once");
    check(rig.app.async_effect_host().failures() == 0, "no failure was reported");
    check(rig.app.async_scope().live() == 0 && rig.app.timers().size() == 0,
          "the run retired, nothing stays scheduled");
    reader.unmount();
}

void test_error_route_and_finally() {
    Rig rig;
    demo::Reader reader;
    rig.mount(reader);
    rig.app.pump_ticks(1);
    for (int i = 0; i < 3; ++i) {
        click(rig.app.root()); // ids 1, 2, then 3 which fails
        rig.app.pump_ticks(1);
        rig.settle(0.6);
    }
    check_text(text_at(rig.app.root(), 1), "boom", "the catch parameter is the error text");
    check_text(text_at(rig.app.root(), 2), "3", "the finally ran after the error route too");
    check(rig.app.async_effect_host().failures() == 0, "a routed error is not a host failure");
    reader.unmount();
}

void test_latest_wins_for_an_idempotent_method() {
    Rig rig;
    demo::Reader reader;
    rig.mount(reader);
    rig.app.pump_ticks(1);
    click(rig.app.root());
    rig.app.pump_ticks(1);
    rig.app.advance(0.1); // the first run's load is in flight
    click(rig.app.root());
    rig.app.pump_ticks(1);
    rig.settle(0.8);
    check(rig.remote.loads == 2, "the replacing run started its own request");
    check(rig.remote.counts == 1, "only the latest run reached its second step");
    check_text(text_at(rig.app.root(), 2), "1",
               "the replaced run's finally never ran: cancellation is not an error");
    check(rig.app.async_effect_host().ignored() == 0,
          "an idempotent start is replaced, not ignored");
    reader.unmount();
}

void test_non_idempotent_second_start_is_ignored() {
    Rig rig;
    demo::Saver saver;
    rig.mount(saver);
    rig.app.pump_ticks(1);
    click(rig.app.root());
    rig.app.pump_ticks(1);
    rig.app.advance(0.1);
    click(rig.app.root()); // while the write runs
    rig.app.pump_ticks(1);
    check(rig.app.async_effect_host().ignored() == 1, "the second click was ignored and counted");
    rig.settle(0.3);
    check(rig.remote.saves == 1, "the write was not started twice or cancelled");
    check_text(text_at(rig.app.root(), 0), "saved-1", "its late result was delivered once");
    check_text(text_at(rig.app.root(), 1), "1", "the finally ran once");
    click(rig.app.root());
    rig.app.pump_ticks(1);
    rig.settle(0.3);
    check_text(text_at(rig.app.root(), 0), "saved-2", "the slot is free again after the run ended");
    saver.unmount();
}

void test_async_handler_try_catch_finally() {
    Rig rig;
    demo::Runner runner;
    rig.mount(runner);
    rig.app.pump_ticks(1);
    click(rig.app.root());
    rig.app.pump_ticks(1);
    rig.settle(0.3);
    check_text(text_at(rig.app.root(), 0), "boom", "the failed await reached the catch");
    check_text(text_at(rig.app.root(), 1), "1", "the finally ran");
    check(rig.app.async_effect_host().failures() == 0, "a caught error is not a host failure");
    runner.unmount();
}

void test_unmount_cancels_the_request() {
    Rig rig;
    demo::Reader reader;
    rig.mount(reader);
    rig.app.pump_ticks(1);
    click(rig.app.root());
    rig.app.pump_ticks(1);
    rig.app.advance(0.1);
    reader.unmount();
    rig.settle(2.0);
    check(rig.remote.counts == 0, "no later step started after unmount");
    check(rig.app.async_scope().live() == 0 && rig.app.timers().size() == 0,
          "nothing is left live or scheduled");
}

void test_a_refused_run_is_a_budget_failure() {
    Rig rig;
    demo::Runner runner;
    rig.mount(runner);
    rig.app.pump_ticks(1);
    rig.app.async_scope().cancel(); // a closed scope refuses the spawn
    click(rig.app.root());
    rig.app.pump_ticks(1);
    check(rig.app.async_effect_host().refused() == 1, "the scope refused the run");
    check(rig.app.async_effect_host().failures() == 1 &&
              rig.app.async_effect_host().last_failure().rfind("Budget", 0) == 0,
          "the refusal is a counted Budget failure, never a throw");
    runner.unmount();
}

// ADR-124 decision 4: a suspended app lets the request complete but runs nothing of what follows.
void test_a_suspended_app_delivers_at_wake() {
    Rig rig;
    demo::Reader reader;
    rig.mount(reader);
    rig.app.pump_ticks(1);
    click(rig.app.root());
    rig.app.pump_ticks(1);
    rig.app.async_effect_host().set_suspended(true);
    rig.settle(1.0);
    check_text(text_at(rig.app.root(), 1), "idle", "no setter ran while suspended");
    check(rig.remote.counts == 0 && rig.app.async_effect_host().parked() == 1,
          "the run waits after its first step");
    rig.app.async_effect_host().set_suspended(false);
    rig.settle(0.6);
    check_text(text_at(rig.app.root(), 1), "ok", "the chain went on after the wake");
    check(rig.remote.counts == 1 && rig.app.async_scope().live() == 0, "and finished");
    reader.unmount();
}

void click_child(tessera::ui::Node& root, std::size_t index) {
    tessera::ui::Event event;
    event.type = tessera::ui::EventType::Click;
    check(root.children().front()->children()[index]->run_event_bindings(event) == 1,
          "the child has a click binding");
}

// ADR-124 decision 1.7: the response for a key the component has left is dropped, with no clause;
// the run's own write of the key does not drop it.
void test_a_response_for_a_stale_key_is_dropped() {
    Rig rig;
    demo::Folder folder;
    rig.mount(folder);
    rig.app.pump_ticks(1);
    click(rig.app.root());
    rig.app.pump_ticks(1);
    click_child(rig.app.root(), 3); // next: the key changes while the load is in flight
    rig.settle(0.4);
    check_text(text_at(rig.app.root(), 0), "idle", "the stale name never reached state");
    check_text(text_at(rig.app.root(), 1), "0", "and no clause ran");
    check(rig.app.async_effect_host().stale_dropped() == 1, "the drop is counted");
    check(rig.app.async_scope().live() == 0, "the run retired");
    click(rig.app.root());
    rig.app.pump_ticks(1);
    rig.settle(0.3);
    check_text(text_at(rig.app.root(), 0), "item-2", "the slot is free, and the current key loads");
    check_text(text_at(rig.app.root(), 1), "1", "with its finally");
    click_child(rig.app.root(), 4); // move: writes the key between its own steps
    rig.app.pump_ticks(1);
    rig.settle(0.6);
    check_text(text_at(rig.app.root(), 1), "5", "the run's own write does not make it stale");
    check(rig.app.async_effect_host().stale_dropped() == 1, "nothing else was dropped");
    folder.unmount();
}

// The run keeps copies of the event's text and of the row it was started from.
void test_handler_values_outlive_the_event() {
    Rig rig;
    demo::Rows rows;
    rig.mount(rows);
    rig.app.pump_ticks(1);
    {
        std::string typed = "a long enough field text to live on the heap";
        rows.handler_1(tessera::ui::TextChangeEvent{typed, typed, 0, 0});
        typed.assign(typed.size(), 'x'); // the borrowed text is gone once the handler returned
    }
    rig.app.pump_ticks(1);
    rig.settle(0.3);
    check_text(text_at(rig.app.root(), 1), "44", "the request was given the event's text");
    check_text(text_at(rig.app.root(), 0), "a long enough field text to live on the heap",
               "and the step after it reads the same text");
    click_child(rig.app.root(), 4); // the second row
    rig.app.pump_ticks(1);
    rig.settle(0.3);
    check_text(text_at(rig.app.root(), 0), "item-7", "the row's own value reached the call");
    rows.unmount();
}

} // namespace

int main() {
    test_handler_values_outlive_the_event();
    test_a_response_for_a_stale_key_is_dropped();
    test_a_suspended_app_delivers_at_wake();
    test_requirements();
    test_chain_values_flow_through_setters();
    test_error_route_and_finally();
    test_latest_wins_for_an_idempotent_method();
    test_non_idempotent_second_start_is_ignored();
    test_async_handler_try_catch_finally();
    test_unmount_cancels_the_request();
    test_a_refused_run_is_a_budget_failure();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen async chain tsx runtime tests passed\n";
    return 0;
}
