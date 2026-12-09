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
    test_json();
    return finish("ir validate async tests");
}
