// SPDX-License-Identifier: MIT
//
// #1728: a `callProp` action of an event-typed callback carries its whole payload record to the
// payload sink (the shape lowering mints for `(e) => onPaint(e)` and for handing a callback prop
// on to a child), a missing payload is skipped not evaluated, and a guard that does not hold
// skips the call.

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
    std::string type;
    double x = 0.0;
    std::int32_t pointer_id = 0;
};

void on_payload(void* context, const std::string& target, std::span<const eval::Value> values) {
    const eval::Value& payload = values.front();
    auto* seen = static_cast<Seen*>(context);
    ++seen->calls;
    seen->target = target;
    if (const eval::Record* record = payload.as_record()) {
        seen->type = record->type;
        if (const eval::Value* x = record->find("x")) {
            seen->x = x->number();
        }
        if (const eval::Value* id = record->find("pointerId")) {
            seen->pointer_id = *id->as_int();
        }
    }
}

ir::Action call_prop(ir::ExprPtr value, ir::ExprPtr guard = nullptr) {
    ir::Action action;
    action.kind = ir::ActionKind::CallProp;
    action.target = "prop::onPaint";
    action.value = std::move(value);
    action.guard = std::move(guard);
    return action;
}

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "ir_eval_prop_event: " << message << "\n";
    }
    return condition;
}

} // namespace

int main() {
    bool ok = true;
    Seen seen;
    eval::Evaluator evaluator;
    evaluator.set_prop_payload_sink(&on_payload, &seen);
    eval::Record payload{"PointerEvent",
                         {{"x", eval::Value::of_float(12.5)},
                          {"y", eval::Value::of_float(3.0)},
                          {"pointerId", eval::Value::of_int(42)},
                          {"button", eval::Value::of_int(2)},
                          {"shift", eval::Value::of_bool(false)},
                          {"ctrl", eval::Value::of_bool(false)},
                          {"alt", eval::Value::of_bool(false)},
                          {"meta", eval::Value::of_bool(false)}}};
    eval::Scope scope{{"e", eval::Value::of_record(std::move(payload))}};

    std::vector<ir::Action> actions;
    actions.push_back(call_prop(ir::make_ref("e")));
    ok = expect(evaluator.run(actions, scope).has_value(), "the call runs") && ok;
    ok = expect(seen.calls == 1 && seen.target == "prop::onPaint" && seen.type == "PointerEvent" &&
                    seen.x == 12.5 && seen.pointer_id == 42,
                "the sink saw the whole PointerEvent record") &&
         ok;

    std::vector<ir::Action> guarded;
    guarded.push_back(call_prop(ir::make_ref("e"), ir::make_literal(false)));
    ok = expect(evaluator.run(guarded, scope).has_value() && seen.calls == 1,
                "a guard that does not hold skips the call") &&
         ok;

    std::vector<ir::Action> bare;
    bare.push_back(call_prop(nullptr));
    ok = expect(evaluator.run(bare, scope).has_value() && seen.calls == 1,
                "a payload-free call evaluates nothing") &&
         ok;

    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "ir_eval_prop_event: ok\n";
    return 0;
}
