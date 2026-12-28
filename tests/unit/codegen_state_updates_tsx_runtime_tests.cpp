// SPDX-License-Identifier: MIT
//
// React's state semantics end to end (state-updates-v1): a handler reads the value of the last
// render after it calls a setter, a functional updater reads the latest one. The components are
// generated from TSX (codegen_state_updates_tsx_emit); every handler also runs in the IR evaluator
// the preview uses, which must agree.

#include "Chip.hpp"
#include "Chips.hpp"
#include "Constants.hpp"
#include "Effects.hpp"
#include "Guard.hpp"
#include "Latest.hpp"
#include "Reducing.hpp"
#include "Updates.hpp"
#include "codegen_state_updates_source.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/appfw/timer_host.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

namespace eval = tessera::compiler::eval;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;
namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void click(ui::Node& node) {
    ui::Event event;
    event.type = ui::EventType::Click;
    (void)ui::dispatch_event_to(node, event);
}

struct Mounted {
    demo::Updates view;
    ui::Node root{900};

    Mounted() {
        view.build(root);
        view.mount();
    }
    // The n-th button; its click also bubbles to the View, whose own handler sets `n` and `seen`.
    ui::Node& button(std::size_t index) {
        return *root.children()[0]->children()[index];
    }
    // The button's handler alone.
    void press(std::size_t index) {
        ui::Event event;
        event.type = ui::EventType::Click;
        (void)button(index).run_event_bindings(event);
        view.update();
    }
};

void test_a_constant_list_renders() {
    demo::Constants view;
    ui::Node root{950};
    view.build(root);
    view.mount();
    ui::Node& box = *root.children()[0];
    const auto text = [&](std::size_t index) -> std::string {
        const ui::Node& node = *box.children()[index];
        return node.paint_data() ? std::string(node.paint_data()->text) : std::string("<none>");
    };
    check(box.children().size() == 9, "two texts, two rows of two and one of three");
    if (box.children().size() != 9) {
        return;
    }
    check(text(0) == "Overview" && text(2) == "Overview" && text(3) == "Details",
          "the constant is indexed and mapped");
    check(text(8) == "More", "a spread of the constant takes its element type");
    click(*box.children()[5]);
    view.update();
    check(text(0) == "Details", "the index follows the state");
    click(box);
    view.update();
    check(view.seen() == "Details", "for...of walks the constant");
    check(box.children().size() == 8 && text(2) == "Overview", "a filtered constant updates");
}

void test_early_returns_and_switch_render_one_branch() {
    demo::Guard view;
    ui::Node root{960};
    view.build(root);
    view.mount();
    const auto shown = [&](std::string_view label) {
        return root.children().size() == 1 && root.children()[0]->paint_data() &&
               root.children()[0]->paint_data()->text == label;
    };
    const auto next = [&] {
        if (root.children().size() == 1) {
            click(*root.children()[0]);
            view.update();
        }
    };
    check(shown("start"), "the first guard renders");
    next();
    check(shown("more"), "a `case` renders after the guard");
    next();
    check(view.step() == 2 && shown("more"), "a fall-through label shares the branch");
    next();
    check(shown("last"), "a braced `case` renders");
    next();
    check(shown("done"), "`default` renders what no case matched");
    next();
    check(view.step() == 5 && root.children().empty(), "`null` renders nothing");
}

void test_an_early_return_component_is_a_row_and_a_conditional() {
    demo::Chips view;
    ui::Node root{970};
    ui::UpdateScheduler scheduler;
    view.build(root);
    view.mount();
    view.attach_scheduler(scheduler);
    ui::Node& box = *root.children()[0];
    // Each instance has a `display: contents` host holding its one element, or nothing.
    const auto shown = [&] {
        std::string out;
        for (const auto& host : box.children()) {
            for (const auto& element : host->children()) {
                if (element->paint_data()) {
                    out += std::string(element->paint_data()->text) + " ";
                }
            }
        }
        return out;
    };
    check(shown() == "Details first last ", "a hidden row renders nothing: " + shown());
    click(box);
    scheduler.flush();
    check(shown() == "Overview last ", "a row and a conditional instance update: " + shown());
    click(box);
    scheduler.flush();
    check(shown() == "Overview Details ", "an instance hides itself: " + shown());
    view.detach_scheduler(scheduler);
}

void test_reads_are_render_time() {
    Mounted at;
    at.press(0);
    check(at.view.n() == 1 && at.view.seen() == 0, "setN(n + 1) twice adds one");
    at.press(1);
    check(at.view.n() == 3 && at.view.seen() == 1, "setN(v => v + 1) twice adds two");
    at.press(2);
    check(at.view.n() == 19, "an updater sees the write before it: (3 + 5) * 2 + 3");
    at.press(6);
    check(at.view.n() == 0 && at.view.seen() == 119, "a condition reads the rendered value");
}

void test_lists_records_and_loops() {
    Mounted at;
    at.press(3);
    check(at.view.names().size() == 2 && at.view.names()[1] == "bc", "list updaters compose");
    at.press(4);
    check(at.view.point().x == 1 && at.view.point().y == 11, "record updaters compose");
    at.press(5);
    check(at.view.point().x == 1 && at.view.point().y == 8,
          "the second whole write replaces the first, as in React");
    at.press(7);
    check(at.view.n() == 2 && at.view.seen() == 0, "a loop: updaters add up, plain sets do not");
}

void test_one_event_is_one_batch() {
    Mounted at;
    click(at.button(0));
    check(at.view.n() == 1 && at.view.seen() == 0,
          "the bubbling handler of the same event still reads the rendered value");
    click(at.button(1));
    check(at.view.n() == 2 && at.view.seen() == 1, "the last write of the event wins");
}

void test_native_setter_is_immediate() {
    Mounted at;
    {
        const ui::StateBatch batch;
        at.view.set_n(at.view.n() + 1);
        at.view.set_n(at.view.n() + 1);
        check(at.view.n() == 2, "developer C++ reads what it assigned");
    }
    check(at.view.n() == 2, "and the end of the batch keeps it");
}

void test_reducer_runs_on_the_latest_state() {
    demo::Reducing view;
    ui::Node root(900);
    view.build(root);
    view.mount();
    click(*root.children()[0]);
    check(view.total().sum == 5, "three dispatches of one handler compose: (1 + 1) * 2 + 1");
}

void test_effects_and_timers() {
    tessera::runtime::ManualClock clock{0.0};
    tessera::runtime::TimerQueue queue{8};
    tessera::appfw::TimerHost host{clock, queue};
    tessera::appfw::ServiceContext services;
    check(services.provide<tessera::appfw::TimerHost>(host).has_value() &&
              services.freeze().has_value(),
          "the timer host is provided");
    demo::Effects view;
    ui::Node root(900);
    view.build(root);
    view.mount(services);
    click(*root.children()[0]);
    view.update();
    check(view.b() == 100, "the effects of one pass read the same rendered value");
    for (int i = 0; i < 3; ++i) {
        clock.advance(0.1);
        queue.fire_due(clock.now_seconds());
    }
    check(view.stale() == 1, "an interval armed with [] keeps the value of its render");
    check(view.live() == 3, "its updater reads the latest one");
    view.unmount();
}

// `useInterval` and `useTimeout` run the callback of the latest render, and a render does not
// restart them: the component renders every 60 ms, less than the period of either timer.
void test_timer_hooks_run_the_latest_callback() {
    tessera::runtime::ManualClock clock{0.0};
    tessera::runtime::TimerQueue queue{8};
    tessera::appfw::TimerHost host{clock, queue};
    tessera::appfw::ServiceContext services;
    check(services.provide<tessera::appfw::TimerHost>(host).has_value() &&
              services.freeze().has_value(),
          "the timer host is provided");
    demo::Latest view;
    ui::Node root(900);
    view.prop_step_ = 1;
    view.build(root);
    view.mount(services);
    check(queue.size() == 2, "one interval and one timeout are armed");
    const auto render = [&] {
        clock.advance(0.06);
        queue.fire_due(clock.now_seconds());
        view.update();
        click(*root.children()[0]);
        view.update();
    };
    render(); // 60 ms, n = 1
    check(view.sum() == 0, "not due yet");
    render(); // 120 ms: the tick at 100 ms adds 1
    check(view.sum() == 1, "the tick reads the n of the latest render, once per callback");
    view.prop_step_ = 10; // what a parent's update writes
    view.update();
    render(); // 180 ms, n = 3
    render(); // 240 ms: the tick at 200 ms adds 3 * 10
    check(view.sum() == 31, "and the latest props and its own last write");
    check(view.last() == -1, "the timeout is not due");
    render(); // 300 ms: the timeout at 250 ms reads n = 4
    check(view.last() == 4, "the timeout reads the latest n, five renders after it was armed");
    view.unmount();
    check(queue.size() == 0, "unmount cancels both");
}

// Runs every inline handler of `Updates` in the evaluator and in the generated component, from the
// same state, and compares the cells.
void test_evaluator_agrees() {
    const std::string text = kStateUpdatesSource;
    jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    check(parsed.ok(), "the fixture parses");
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Updates.tsx", parsed.root.get(), &analyzed, &map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "demo");
    check(lowered.has_value(), "the fixture lowers");
    if (!lowered) {
        return;
    }
    const ir::Component* component = nullptr;
    for (const ir::Component& candidate : lowered->components) {
        component = candidate.name == "Updates" ? &candidate : component;
    }
    check(component != nullptr && component->handlers.size() == 9, "Updates has nine handlers");
    if (component == nullptr) {
        return;
    }
    eval::Evaluator evaluator;
    eval::Scope scope;
    for (const ir::State& state : component->state) {
        auto initial = evaluator.evaluate(*state.initial, {});
        check(initial.has_value(), "an initial value evaluates");
        if (initial) {
            scope[state.id] = std::move(*initial);
        }
    }
    Mounted at;
    // Two rounds, so the second starts from a state with non-zero cells and names in the list.
    for (int round = 0; round < 2; ++round) {
        for (std::size_t button = 0; button < 8; ++button) {
            const std::string& id = component->root.children[button].events.at("onClick");
            for (const ir::Handler& handler : component->handlers) {
                if (handler.id == id) {
                    check(evaluator.run(handler.actions, scope).has_value(), "the handler runs");
                }
            }
            at.press(button);
            const std::string where = "button " + std::to_string(button);
            check(*scope["state::n"].as_int() == at.view.n(), "n agrees after " + where);
            check(*scope["state::seen"].as_int() == at.view.seen(), "seen agrees after " + where);
            check(scope["state::names"].as_list()->size() == at.view.names().size(),
                  "names agrees after " + where);
            const eval::Record* const point = scope["state::point"].as_record();
            check(point != nullptr && *point->fields[0].value.as_int() == at.view.point().x &&
                      *point->fields[1].value.as_int() == at.view.point().y,
                  "point agrees after " + where);
        }
    }
}

} // namespace

int main() {
    test_a_constant_list_renders();
    test_early_returns_and_switch_render_one_branch();
    test_an_early_return_component_is_a_row_and_a_conditional();
    test_reads_are_render_time();
    test_lists_records_and_loops();
    test_one_event_is_one_batch();
    test_native_setter_is_immediate();
    test_reducer_runs_on_the_latest_state();
    test_effects_and_timers();
    test_timer_hooks_run_the_latest_callback();
    test_evaluator_agrees();
    return failures == 0 ? 0 : 1;
}
