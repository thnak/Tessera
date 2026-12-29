// SPDX-License-Identifier: MIT
//
// #1069: a `callProp` action of a scalar callback carries its evaluated argument to the payload
// sink; a guard that does not hold skips the call; a malformed argument is an error even without a
// sink.

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/action.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace eval = tessera::compiler::eval;

struct Seen {
    int calls = 0;
    std::string target;
    std::int32_t number = 0;
    std::size_t count = 0;
};

void on_payload(void* context, const std::string& target, std::span<const eval::Value> values) {
    const eval::Value& payload = values.front();
    auto* seen = static_cast<Seen*>(context);
    ++seen->calls;
    seen->target = target;
    seen->count = values.size();
    if (const std::int32_t* number = payload.as_int()) {
        seen->number = *number;
    }
}

ir::Action call_prop(ir::ExprPtr value, ir::ExprPtr guard = nullptr) {
    ir::Action action;
    action.kind = ir::ActionKind::CallProp;
    action.target = "prop::onChange";
    action.value = std::move(value);
    action.guard = std::move(guard);
    return action;
}

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "ir_eval_prop_payload: " << message << "\n";
    }
    return condition;
}

} // namespace

int main() {
    bool ok = true;
    Seen seen;
    eval::Evaluator evaluator;
    evaluator.set_prop_payload_sink(&on_payload, &seen);
    eval::Scope scope{{"state::n", eval::Value::of_int(5)}};

    std::vector<ir::Action> actions;
    actions.push_back(call_prop(
        ir::make_binary("+", ir::make_ref("state::n"), ir::make_literal(std::int64_t{2}))));
    ok = expect(evaluator.run(actions, scope).has_value(), "the call runs") && ok;
    ok = expect(seen.calls == 1 && seen.target == "prop::onChange" && seen.number == 7,
                "the sink saw the evaluated argument 7") &&
         ok;

    std::vector<ir::Action> guarded;
    guarded.push_back(call_prop(ir::make_literal(std::int64_t{1}), ir::make_literal(false)));
    ok = expect(evaluator.run(guarded, scope).has_value() && seen.calls == 1,
                "a guard that does not hold skips the call") &&
         ok;

    // ADR-162: several arguments are in `args` and reach the sink together, in order.
    ir::Action several = call_prop(nullptr);
    several.args.push_back(ir::make_ref("state::n"));
    several.args.push_back(ir::make_literal(std::int64_t{9}));
    std::vector<ir::Action> pair;
    pair.push_back(std::move(several));
    ok = expect(evaluator.run(pair, scope).has_value() && seen.calls == 2 && seen.number == 5 &&
                    seen.count == 2,
                "both arguments reach the sink") &&
         ok;

    std::vector<ir::Action> broken;
    broken.push_back(call_prop(ir::make_ref("state::missing")));
    eval::Evaluator no_sink;
    ok = expect(!no_sink.run(broken, scope).has_value(),
                "a malformed argument is an error even without a sink") &&
         ok;

    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "ir_eval_prop_payload: ok\n";
    return 0;
}
