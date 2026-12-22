// SPDX-License-Identifier: MIT
//
// React's state semantics end to end (state-updates-v1): a handler reads the value of the last
// render after it calls a setter, a functional updater reads the latest one. The components are
// generated from TSX (codegen_state_updates_tsx_emit); every handler also runs in the IR evaluator
// the preview uses, which must agree.

#include "Effects.hpp"
#include "Reducing.hpp"
#include "Updates.hpp"
#include "codegen_state_updates_source.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/appfw/timer_host.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/event.hpp"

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

// Runs every inline handler of `Updates` in the evaluator and in the generated component, from the
// same state, and compares the cells.
void test_evaluator_agrees() {
    const std::string text = kStateUpdatesSource;
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    check(parsed.ok(), "the fixture parses");
    const rules::AnalyzedModule analyzed = rules::analyze_module(*parsed.root, map);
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
    test_reads_are_render_time();
    test_lists_records_and_loops();
    test_one_event_is_one_batch();
    test_native_setter_is_immediate();
    test_reducer_runs_on_the_latest_state();
    test_effects_and_timers();
    test_evaluator_agrees();
    return failures == 0 ? 0 : 1;
}
