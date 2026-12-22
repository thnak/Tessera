// SPDX-License-Identifier: MIT

// IR validation of the timer actions (ADR-104, docs/specs/ir-v1.md section 2.1): the shape of a
// `startTimer` / `clearTimer`, and that an effect owns every timer it starts.

#include "ir_validate_util.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>

namespace {

using namespace ir_test;

ir::Action start_timer(const std::string& id, const std::string& callback) {
    ir::Action action;
    action.kind = ir::ActionKind::StartTimer;
    action.target = id;
    action.value = ir::make_literal(std::int64_t{1000});
    action.method = "interval";
    action.callback = callback;
    return action;
}

ir::Action clear_timer(const std::string& id) {
    ir::Action action;
    action.kind = ir::ActionKind::ClearTimer;
    action.target = id;
    return action;
}

ir::Handler handler(ir::IrModule& module, const std::string& id) {
    ir::Handler result;
    result.id = id;
    result.source = list(module).source;
    return result;
}

// An effect running `handler::91`, which starts `timer::1` with the callback `handler::90`.
// `tweak` edits the effect's handler before it is added.
void add_timer_effect(ir::IrModule& module, const std::function<void(ir::Handler&)>& tweak = {}) {
    ir::Component& component = list(module);
    component.handlers.push_back(handler(module, "handler::90"));
    ir::Handler body = handler(module, "handler::91");
    body.actions.push_back(start_timer("timer::1", "handler::90"));
    if (tweak) {
        tweak(body);
    }
    component.handlers.push_back(std::move(body));
    ir::Effect effect;
    effect.id = "effect::tm";
    effect.handler = "handler::91";
    effect.source = component.source;
    component.effects.push_back(std::move(effect));
}

void test_valid_timer() {
    expect("an effect that starts a timer", [](auto& m) { add_timer_effect(m); }, "");
    expect(
        "an effect that starts and clears the same timer",
        [](auto& m) {
            add_timer_effect(
                m, [](ir::Handler& body) { body.actions.push_back(clear_timer("timer::1")); });
        },
        "");
}

void test_start_shape() {
    expect(
        "a timer kind that is neither timeout nor interval",
        [](auto& m) {
            add_timer_effect(m, [](ir::Handler& body) { body.actions[0].method = "tick"; });
        },
        kMalformed);
    expect(
        "a timer id without a call-site number",
        [](auto& m) {
            add_timer_effect(m, [](ir::Handler& body) { body.actions[0].target = "timer::"; });
        },
        kMalformed);
    expect(
        "a timer with no delay",
        [](auto& m) {
            add_timer_effect(m, [](ir::Handler& body) { body.actions[0].value.reset(); });
        },
        kMalformed);
    expect(
        "a callback that is not a handler of the component",
        [](auto& m) {
            add_timer_effect(m, [](ir::Handler& body) { body.actions[0].callback = "handler::7"; });
        },
        kUnresolved);
    expect(
        "a callback that takes a parameter",
        [](auto& m) {
            add_timer_effect(m, [&m](ir::Handler&) {
                list(m).handlers.back().params.push_back({"e", "TextChangeEvent"});
            });
        },
        kMalformed);
}

void test_ownership() {
    expect(
        "a timer started in a handler that is not an effect",
        [](auto& m) {
            add_timer_effect(m);
            ir::Handler stray = handler(m, "handler::92");
            stray.actions.push_back(start_timer("timer::2", "handler::90"));
            list(m).handlers.push_back(std::move(stray));
        },
        kUnsupported);
    expect(
        "a timer call site started twice",
        [](auto& m) {
            add_timer_effect(m, [](ir::Handler& body) {
                body.actions.push_back(start_timer("timer::1", "handler::90"));
            });
        },
        kDuplicate);
    expect(
        "a clear of a call site the effect did not start",
        [](auto& m) {
            add_timer_effect(
                m, [](ir::Handler& body) { body.actions.push_back(clear_timer("timer::9")); });
        },
        kUnresolved);
    expect(
        "a clear that carries a callback",
        [](auto& m) {
            add_timer_effect(m, [](ir::Handler& body) {
                ir::Action clear = clear_timer("timer::1");
                clear.callback = "handler::90";
                body.actions.push_back(std::move(clear));
            });
        },
        kMalformed);
    expect(
        "a clear that carries keepAlive",
        [](auto& m) {
            add_timer_effect(m, [](ir::Handler& body) {
                ir::Action clear = clear_timer("timer::1");
                clear.keep_alive = true;
                body.actions.push_back(std::move(clear));
            });
        },
        kMalformed);
    expect(
        "a clear that asks for the latest callback",
        [](auto& m) {
            add_timer_effect(m, [](ir::Handler& body) {
                ir::Action clear = clear_timer("timer::1");
                clear.latest_callback = true;
                body.actions.push_back(std::move(clear));
            });
        },
        kMalformed);
}

// Issue #1611: the `now` clock of `useNow` writes a float state cell and runs no callback.
void add_clock_effect(ir::IrModule& module, const std::string& type,
                      const std::function<void(ir::Action&)>& tweak = {}) {
    ir::State cell;
    cell.id = "state::now";
    cell.name = "now";
    cell.type = type;
    cell.initial = type == "float" ? ir::make_literal(0.0) : ir::make_literal(std::int64_t{0});
    list(module).state.push_back(std::move(cell));
    add_timer_effect(module, [&](ir::Handler& body) {
        body.actions[0].method = "now";
        body.actions[0].callback.clear();
        body.actions[0].result = "state::now";
        if (tweak) {
            tweak(body.actions[0]);
        }
    });
}

void test_clock() {
    expect("a clock that writes a float cell", [](auto& m) { add_clock_effect(m, "float"); }, "");
    expect(
        "a clock that writes an int cell", [](auto& m) { add_clock_effect(m, "int"); }, kMalformed);
    expect(
        "a clock that writes no cell",
        [](auto& m) { add_clock_effect(m, "float", [](ir::Action& a) { a.result = "state::x"; }); },
        kUnresolved);
    expect(
        "a clock with a callback",
        [](auto& m) {
            add_clock_effect(m, "float", [](ir::Action& a) { a.callback = "handler::90"; });
        },
        kMalformed);
    ir::IrModule module = make_valid_module();
    add_clock_effect(module, "float");
    const std::string text = ir::to_text(ir::to_json(module));
    check(text.find("\"timer\": \"now\"") != std::string::npos, "the clock kind is written");
    check(text.find("\"state\": \"state::now\"") != std::string::npos, "with its state cell");
}

void test_json() {
    ir::IrModule module = make_valid_module();
    add_timer_effect(module);
    const std::string text = ir::to_text(ir::to_json(module));
    check(text.find("\"kind\": \"startTimer\"") != std::string::npos, "the start is written");
    check(text.find("\"timer\": \"interval\"") != std::string::npos, "with its timer kind");
    check(text.find("\"callback\": \"handler::90\"") != std::string::npos, "and its callback");
    check(text.find("keepAlive") == std::string::npos, "an unmarked timer writes no keepAlive");
    check(text.find("\"latest\"") == std::string::npos, "nor the latest-callback mark");
    for (ir::Handler& handler : list(module).handlers) {
        for (ir::Action& action : handler.actions) {
            if (action.kind == ir::ActionKind::StartTimer) {
                action.keep_alive = true;
                action.latest_callback = true;
            }
        }
    }
    const std::string marked = ir::to_text(ir::to_json(module));
    check(marked.find("\"keepAlive\": true") != std::string::npos,
          "keepAlive true is written when set");
    check(marked.find("\"latest\": true") != std::string::npos,
          "the latest-callback mark is written when set");
}

} // namespace

int main() {
    test_valid_timer();
    test_start_shape();
    test_ownership();
    test_json();
    test_clock();
    return finish("ir validate timer tests");
}
