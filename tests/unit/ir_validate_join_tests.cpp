// SPDX-License-Identifier: MIT

// IR validation of `join` actions (ADR-124 slice 6, docs/specs/ir-v1.md section 2.1): `Promise.all`
// / `race` / `allSettled` over 2 to 8 awaited service calls, their binding rules, where a join may
// appear and the error route.

#include "ir_validate_util.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace ir_test;

ir::Action await_sleep(std::int64_t ms = 500) {
    ir::Action action;
    action.kind = ir::ActionKind::Await;
    action.method = "sleep";
    action.value = ir::make_literal(ms);
    return action;
}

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

// An async event handler `handler::93` and the service it awaits; `tweak` writes its actions.
void add_async_handler(ir::IrModule& module, const std::function<void(ir::Handler&)>& tweak) {
    ir::Component& component = list(module);
    component.services.push_back(
        {"svc::api", "api", "demo::Api", "demo/api.hpp", component.source});
    ir::Handler body;
    body.id = "handler::93";
    body.source = component.source;
    body.async = true;
    tweak(body);
    component.handlers.push_back(std::move(body));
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

} // namespace

int main() {
    test_joins();
    return finish("ir validate join tests");
}
