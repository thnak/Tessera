// SPDX-License-Identifier: MIT

// IR validation of task-local `await` (issue #1524, ADR-104 decision 2): `CreateTask` and
// `Await` of `method` `task`, their scope, single-use and error-route rules.

#include "ir_validate_util.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>

namespace {

using namespace ir_test;

ir::Action create_task(const std::string& result = "pending", const std::string& type = "string") {
    ir::Action action;
    action.kind = ir::ActionKind::CreateTask;
    action.target = "svc::api";
    action.callee = "load";
    action.args.push_back(ir::make_literal(std::int64_t{1}));
    action.result = result;
    action.result_type = type;
    return action;
}

ir::Action await_task(const std::string& target = "pending", const std::string& result = "name",
                      const std::string& type = "string") {
    ir::Action action;
    action.kind = ir::ActionKind::Await;
    action.method = "task";
    action.target = target;
    if (!result.empty()) {
        action.result = result;
        action.result_type = type;
    }
    return action;
}

void add_service(ir::IrModule& module) {
    list(module).services.push_back(
        {"svc::api", "api", "demo::Api", "demo/api.hpp", list(module).source});
}

void add_async_effect(ir::IrModule& module, const std::function<void(ir::Handler&)>& tweak) {
    ir::Component& component = list(module);
    ir::Handler body;
    body.id = "handler::91";
    body.source = component.source;
    tweak(body);
    component.handlers.push_back(std::move(body));
    ir::Effect effect;
    effect.id = "effect::as";
    effect.handler = "handler::91";
    effect.async = true;
    effect.source = component.source;
    component.effects.push_back(std::move(effect));
}

ir::Handler handler(ir::IrModule& module, const std::string& id) {
    ir::Handler result;
    result.id = id;
    result.source = list(module).source;
    return result;
}

void test_task_locals() {
    expect(
        "a task local created and awaited once",
        [](auto& m) {
            add_service(m);
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.clear();
                body.actions.push_back(create_task());
                body.actions.push_back(await_task());
            });
        },
        "");
    expect(
        "a task created at top level and awaited in a try body",
        [](auto& m) {
            add_service(m);
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.clear();
                body.actions.push_back(create_task());
                ir::Action attempt;
                attempt.kind = ir::ActionKind::Try;
                attempt.has_catch = true;
                attempt.then_actions.push_back(await_task());
                body.actions.push_back(std::move(attempt));
            });
        },
        "");
    expect(
        "a task local that is never awaited",
        [](auto& m) {
            add_service(m);
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.clear();
                body.actions.push_back(create_task());
            });
        },
        kMalformed);
    expect(
        "a task local awaited twice",
        [](auto& m) {
            add_service(m);
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.clear();
                body.actions.push_back(create_task());
                body.actions.push_back(await_task("pending", "a"));
                body.actions.push_back(await_task("pending", "b"));
            });
        },
        kMalformed);
    expect(
        "awaiting a task local that was never created",
        [](auto& m) {
            add_service(m);
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.clear();
                body.actions.push_back(await_task());
            });
        },
        kUnresolved);
    expect(
        "binding a task that returns no value",
        [](auto& m) {
            add_service(m);
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.clear();
                body.actions.push_back(create_task("pending", "void"));
                body.actions.push_back(await_task("pending", "name", "void"));
            });
        },
        kMalformed);
    expect(
        "a task local created inside an if",
        [](auto& m) {
            add_service(m);
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.clear();
                ir::Action branch;
                branch.kind = ir::ActionKind::If;
                branch.guard = ir::make_literal(true);
                branch.then_actions.push_back(create_task());
                branch.then_actions.push_back(await_task());
                body.actions.push_back(std::move(branch));
            });
        },
        kUnsupported);
    expect(
        "a task local in a non-async handler",
        [](auto& m) {
            add_service(m);
            ir::Handler stray = handler(m, "handler::92");
            stray.actions.push_back(create_task());
            stray.actions.push_back(await_task());
            list(m).handlers.push_back(std::move(stray));
        },
        kUnsupported);
    expect(
        "a task local with no result type",
        [](auto& m) {
            add_service(m);
            add_async_effect(m, [](ir::Handler& body) {
                body.actions.clear();
                body.actions.push_back(create_task("pending", ""));
                body.actions.push_back(await_task());
            });
        },
        kMalformed);

    ir::IrModule module = make_valid_module();
    add_service(module);
    add_async_effect(module, [](ir::Handler& body) {
        body.actions.clear();
        body.actions.push_back(create_task());
        body.actions.push_back(await_task());
    });
    const std::string text = ir::to_text(ir::to_json(module));
    check(text.find("\"kind\": \"createTask\"") != std::string::npos,
          "the task creation is written");
    check(text.find("\"await\": \"task\"") != std::string::npos,
          "the await of the task local is written");
    check(text.find("\"target\": \"pending\"") != std::string::npos,
          "with the local name in target");
}

} // namespace

int main() {
    test_task_locals();
    return finish("ir validate async task tests");
}
