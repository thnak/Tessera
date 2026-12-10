// SPDX-License-Identifier: MIT

// IR validation of async effects (ADR-104 decision 2, docs/specs/ir-v1.md section 2.1): the shape
// of an `await` action, and that it appears only at the top level of an async effect's handler.

#include "ir_validate_util.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>

namespace {

using namespace ir_test;

ir::Action await_sleep(std::int64_t ms = 500) {
    ir::Action action;
    action.kind = ir::ActionKind::Await;
    action.method = "sleep";
    action.value = ir::make_literal(ms);
    return action;
}

ir::Handler handler(ir::IrModule& module, const std::string& id) {
    ir::Handler result;
    result.id = id;
    result.source = list(module).source;
    return result;
}

// An async effect running `handler::91`, whose body is one `await sleep(500)`. `tweak` edits the
// handler before it is added and the effect after.
void add_async_effect(ir::IrModule& module, const std::function<void(ir::Handler&)>& tweak = {},
                      const std::function<void(ir::Effect&)>& tweak_effect = {}) {
    ir::Component& component = list(module);
    ir::Handler body = handler(module, "handler::91");
    body.actions.push_back(await_sleep());
    if (tweak) {
        tweak(body);
    }
    component.handlers.push_back(std::move(body));
    ir::Effect effect;
    effect.id = "effect::as";
    effect.handler = "handler::91";
    effect.async = true;
    effect.source = component.source;
    if (tweak_effect) {
        tweak_effect(effect);
    }
    component.effects.push_back(std::move(effect));
}

void test_valid() {
    expect("an async effect that sleeps", [](auto& m) { add_async_effect(m); }, "");
    expect(
        "an async effect with steps either side of the sleep",
        [](auto& m) {
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.push_back(await_sleep(10));
                body.actions.push_back(await_sleep(20));
            });
        },
        "");
}

void test_await_shape() {
    expect(
        "an await of something other than sleep",
        [](auto& m) {
            add_async_effect(m, [](ir::Handler& body) { body.actions[0].method = "fetch"; });
        },
        kMalformed);
    expect(
        "an await with no delay",
        [](auto& m) {
            add_async_effect(m, [](ir::Handler& body) { body.actions[0].value.reset(); });
        },
        kMalformed);
    expect(
        "an await that carries a target",
        [](auto& m) {
            add_async_effect(m, [](ir::Handler& body) { body.actions[0].target = "state::x"; });
        },
        kMalformed);
}

void test_placement() {
    expect(
        "an await in a handler that is not an async effect",
        [](auto& m) {
            add_async_effect(m);
            ir::Handler stray = handler(m, "handler::92");
            stray.actions.push_back(await_sleep());
            list(m).handlers.push_back(std::move(stray));
        },
        kUnsupported);
    expect(
        "an await in an effect that is not marked async",
        [](auto& m) { add_async_effect(m, {}, [](ir::Effect& effect) { effect.async = false; }); },
        kUnsupported);
    expect(
        "an await inside an if of an async effect",
        [](auto& m) {
            add_async_effect(m, [](ir::Handler& body) {
                ir::Action branch;
                branch.kind = ir::ActionKind::If;
                branch.guard = ir::make_literal(true);
                branch.then_actions.push_back(await_sleep());
                body.actions.push_back(std::move(branch));
            });
        },
        kUnsupported);
    expect(
        "an async effect with a cleanup",
        [](auto& m) {
            list(m).handlers.push_back(handler(m, "handler::93"));
            add_async_effect(m, {}, [](ir::Effect& effect) { effect.cleanup = "handler::93"; });
        },
        kMalformed);
}

// Issue #1524: an awaited service call and a try.
ir::Action await_call(const std::string& result = {}) {
    ir::Action action;
    action.kind = ir::ActionKind::Await;
    action.method = "call";
    action.target = "svc::api";
    action.callee = "load";
    action.args.push_back(ir::make_literal(std::int64_t{1}));
    if (!result.empty()) {
        action.result = result;
        action.result_type = "string";
    }
    return action;
}

void add_service(ir::IrModule& module) {
    list(module).services.push_back(
        {"svc::api", "api", "demo::Api", "demo/api.hpp", list(module).source});
}

void test_service_await_and_try() {
    expect(
        "an awaited service call binding a result that a later action reads",
        [](auto& m) {
            add_service(m);
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.clear();
                body.actions.push_back(await_call("name"));
            });
        },
        "");
    expect(
        "an awaited call that names an unknown requirement",
        [](auto& m) {
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.clear();
                body.actions.push_back(await_call());
            });
        },
        kUnresolved);
    expect(
        "a bound result with no type",
        [](auto& m) {
            add_service(m);
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.clear();
                ir::Action call = await_call("name");
                call.result_type.clear();
                body.actions.push_back(std::move(call));
            });
        },
        kMalformed);
    expect(
        "a try with an await in its try body and a catch variable",
        [](auto& m) {
            add_service(m);
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.clear();
                ir::Action attempt;
                attempt.kind = ir::ActionKind::Try;
                attempt.has_catch = true;
                attempt.result = "e";
                attempt.then_actions.push_back(await_call());
                body.actions.push_back(std::move(attempt));
            });
        },
        "");
    expect(
        "an await inside a catch body",
        [](auto& m) {
            add_service(m);
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.clear();
                ir::Action attempt;
                attempt.kind = ir::ActionKind::Try;
                attempt.has_catch = true;
                attempt.then_actions.push_back(await_call());
                attempt.catch_actions.push_back(await_sleep());
                body.actions.push_back(std::move(attempt));
            });
        },
        kUnsupported);
    expect(
        "a try with neither catch nor finally",
        [](auto& m) {
            add_service(m);
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.clear();
                ir::Action attempt;
                attempt.kind = ir::ActionKind::Try;
                attempt.then_actions.push_back(await_call());
                body.actions.push_back(std::move(attempt));
            });
        },
        kMalformed);
    expect(
        "a try in a handler that is not an async effect",
        [](auto& m) {
            ir::Handler stray = handler(m, "handler::92");
            ir::Action attempt;
            attempt.kind = ir::ActionKind::Try;
            ir::Action stop;
            stop.kind = ir::ActionKind::StopPropagation;
            attempt.finally_actions.push_back(std::move(stop));
            stray.actions.push_back(std::move(attempt));
            list(m).handlers.push_back(std::move(stray));
        },
        kUnsupported);
    expect(
        "a catch variable is not visible after the try",
        [](auto& m) {
            add_service(m);
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.clear();
                ir::Action attempt;
                attempt.kind = ir::ActionKind::Try;
                attempt.has_catch = true;
                attempt.result = "e";
                attempt.then_actions.push_back(await_call());
                body.actions.push_back(std::move(attempt));
                ir::Action read = await_sleep();
                read.value = ir::make_ref("e");
                body.actions.push_back(std::move(read));
            });
        },
        kUnresolved);
}

// ADR-124: an async *event* handler (`Handler::async`), not the body of an async effect. `tweak`
// edits the handler before it is added; the default body is a try over one awaited call with a
// catch.
void add_async_handler(ir::IrModule& module, const std::function<void(ir::Handler&)>& tweak = {}) {
    add_service(module);
    ir::Handler body = handler(module, "handler::93");
    body.async = true;
    ir::Action attempt;
    attempt.kind = ir::ActionKind::Try;
    attempt.has_catch = true;
    attempt.result = "e";
    attempt.then_actions.push_back(await_call());
    body.actions.push_back(std::move(attempt));
    if (tweak) {
        tweak(body);
    }
    list(module).handlers.push_back(std::move(body));
}

void test_async_handlers() {
    expect("an async handler with an error route", [](auto& m) { add_async_handler(m); }, "");
    expect(
        "a handler that awaits but is not marked async",
        [](auto& m) { add_async_handler(m, [](ir::Handler& body) { body.async = false; }); },
        kUnsupported);
    expect(
        "a handler marked async that awaits nothing",
        [](auto& m) { add_async_handler(m, [](ir::Handler& body) { body.actions.clear(); }); },
        kMalformed);
    expect(
        "an async handler with a parameter",
        [](auto& m) {
            add_async_handler(m, [](ir::Handler& body) { body.params.push_back({"e", "int"}); });
        },
        kUnsupported);
    expect(
        "an awaited call outside a try with a catch (no error route)",
        [](auto& m) {
            add_async_handler(m, [](ir::Handler& body) {
                body.actions.clear();
                body.actions.push_back(await_call());
            });
        },
        kUnsupported);
    expect(
        "a try with only a finally is no error route",
        [](auto& m) {
            add_async_handler(m, [](ir::Handler& body) {
                body.actions[0].has_catch = false;
                body.actions[0].result.clear();
                ir::Action noop;
                noop.kind = ir::ActionKind::If;
                noop.guard = ir::make_literal(true);
                body.actions[0].finally_actions.push_back(std::move(noop));
            });
        },
        kUnsupported);
    expect(
        "an await of an async handler inside an if",
        [](auto& m) {
            add_async_handler(m, [](ir::Handler& body) {
                ir::Action branch;
                branch.kind = ir::ActionKind::If;
                branch.guard = ir::make_literal(true);
                branch.then_actions.push_back(await_sleep());
                body.actions.push_back(std::move(branch));
            });
        },
        kUnsupported);
    expect(
        "nine steps in one async handler",
        [](auto& m) {
            add_async_handler(m, [](ir::Handler& body) {
                for (int i = 0; i < 8; ++i) {
                    body.actions[0].then_actions.push_back(await_sleep(i + 1));
                }
            });
        },
        kUnsupported);
    expect(
        "nine async handlers in one component",
        [](auto& m) {
            add_async_handler(m);
            for (int i = 0; i < 8; ++i) {
                ir::Handler more = handler(m, "handler::" + std::to_string(100 + i));
                more.async = true;
                ir::Action attempt;
                attempt.kind = ir::ActionKind::Try;
                attempt.has_catch = true;
                attempt.then_actions.push_back(await_call());
                more.actions.push_back(std::move(attempt));
                list(m).handlers.push_back(std::move(more));
            }
        },
        kUnsupported);
    ir::IrModule module = make_valid_module();
    add_async_handler(module,
                      [](ir::Handler& body) { body.actions[0].then_actions[0].idempotent = true; });
    const std::string text = ir::to_text(ir::to_json(module));
    check(text.find("\"async\": true") != std::string::npos, "the handler is written async");
    check(text.find("\"idempotent\": true") != std::string::npos, "and the await its flag");
}

// ADR-124 slice 6: a `join` action over awaited calls. `results` names the children (empty:
// unbound).
ir::Action join_of(const std::string& method, const std::vector<std::string>& results) {
    ir::Action join;
    join.kind = ir::ActionKind::Join;
    join.method = method;
    for (const std::string& result : results) {
        ir::Action child = await_call(result);
        child.result_type = "string";
        join.then_actions.push_back(std::move(child));
    }
    return join;
}

// The handler's body is `try { <actions> } catch (e) {}` (or the bare actions when `routed` is
// off).
void add_join_handler(ir::IrModule& module, ir::Action join, bool routed = true) {
    add_async_handler(module, [&](ir::Handler& body) {
        body.actions.clear();
        if (!routed) {
            body.actions.push_back(std::move(join));
            return;
        }
        ir::Action attempt;
        attempt.kind = ir::ActionKind::Try;
        attempt.has_catch = true;
        attempt.then_actions.push_back(std::move(join));
        body.actions.push_back(std::move(attempt));
    });
}

void test_joins() {
    expect(
        "an all join with a destructured tuple",
        [](auto& m) { add_join_handler(m, join_of("all", {"a", "b"})); }, "");
    expect(
        "an all join that binds nothing",
        [](auto& m) { add_join_handler(m, join_of("all", {"", ""})); }, "");
    expect(
        "an allSettled join needs no error route",
        [](auto& m) { add_join_handler(m, join_of("allSettled", {"a", "b"}), false); }, "");
    expect(
        "a race join with a winner",
        [](auto& m) {
            ir::Action race = join_of("race", {"", ""});
            race.result = "r";
            race.result_type = "string";
            add_join_handler(m, std::move(race));
        },
        "");
    expect(
        "an all join outside a try with a catch has no error route",
        [](auto& m) { add_join_handler(m, join_of("all", {"a", "b"}), false); }, kUnsupported);
    expect(
        "a join of one child", [](auto& m) { add_join_handler(m, join_of("all", {"a"})); },
        kMalformed);
    expect(
        "a join of nine children",
        [](auto& m) {
            add_join_handler(m, join_of("all", {"a", "b", "c", "d", "e", "f", "g", "h", "i"}));
        },
        kMalformed);
    expect(
        "a join with an unknown method",
        [](auto& m) { add_join_handler(m, join_of("any", {"a", "b"})); }, kMalformed);
    expect(
        "a destructured join that names only some children",
        [](auto& m) { add_join_handler(m, join_of("all", {"a", ""})); }, kMalformed);
    expect(
        "a race whose children bind names",
        [](auto& m) { add_join_handler(m, join_of("race", {"a", "b"})); }, kMalformed);
    expect(
        "an all join with a result of its own",
        [](auto& m) {
            ir::Action join = join_of("all", {"a", "b"});
            join.result = "r";
            join.result_type = "string";
            add_join_handler(m, std::move(join));
        },
        kMalformed);
    expect(
        "a join child that is not an awaited call",
        [](auto& m) {
            ir::Action join = join_of("all", {"", ""});
            join.then_actions[0] = await_sleep();
            add_join_handler(m, std::move(join));
        },
        kMalformed);
    expect(
        "a join inside an if branch",
        [](auto& m) {
            add_async_handler(m, [](ir::Handler& body) {
                body.actions.clear();
                ir::Action attempt;
                attempt.kind = ir::ActionKind::Try;
                attempt.has_catch = true;
                ir::Action branch;
                branch.kind = ir::ActionKind::If;
                branch.guard = ir::make_literal(true);
                branch.then_actions.push_back(join_of("all", {"a", "b"}));
                attempt.then_actions.push_back(std::move(branch));
                body.actions.push_back(std::move(attempt));
            });
        },
        kUnsupported);
    expect(
        "a destructured name is visible to a later action",
        [](auto& m) {
            add_async_handler(m, [](ir::Handler& body) {
                body.actions.clear();
                ir::Action attempt;
                attempt.kind = ir::ActionKind::Try;
                attempt.has_catch = true;
                attempt.then_actions.push_back(join_of("all", {"a", "b"}));
                ir::Action read = await_sleep();
                read.value = ir::make_ref("b");
                attempt.then_actions.push_back(std::move(read));
                body.actions.push_back(std::move(attempt));
            });
        },
        "");
    ir::IrModule module = make_valid_module();
    add_join_handler(module, join_of("allSettled", {"a", "b"}), false);
    const std::string text = ir::to_text(ir::to_json(module));
    check(text.find("\"kind\": \"join\"") != std::string::npos, "the join is written");
    check(text.find("\"join\": \"allSettled\"") != std::string::npos, "with its method");
    check(text.find("\"children\"") != std::string::npos, "and its children");
}

void test_json() {
    ir::IrModule module = make_valid_module();
    add_async_effect(module);
    const std::string text = ir::to_text(ir::to_json(module));
    check(text.find("\"async\": true") != std::string::npos, "the effect is written async");
    check(text.find("\"kind\": \"await\"") != std::string::npos, "the await is written");
    check(text.find("\"await\": \"sleep\"") != std::string::npos, "with what it waits on");
    check(text.find("\"delayMs\"") != std::string::npos, "and its delay");
    ir::IrModule plain = make_valid_module();
    check(ir::to_text(ir::to_json(plain)).find("\"async\"") == std::string::npos,
          "a module without an async effect writes no async member");
}

} // namespace

int main() {
    test_valid();
    test_await_shape();
    test_placement();
    test_service_await_and_try();
    test_async_handlers();
    test_joins();
    test_json();
    return finish("ir validate async tests");
}
