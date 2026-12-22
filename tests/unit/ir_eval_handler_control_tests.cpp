// SPDX-License-Identifier: MIT
//
// Issue #1533 slice C: the evaluator's loop jumps and early return. `break` skips the remaining
// items, `continue` skips the rest of one iteration, a bare return ends the handler from any
// depth, an inner loop absorbs its own jumps, and each iteration still charges one budget step.
// A refused handler (budget spent mid-loop) leaves no copy-back: the session runs against a
// copied scope, exactly as `PreviewSession` does, and the copy is discarded on error.

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace eval = tessera::compiler::eval;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "ir_eval_handler_control: " << message << "\n";
        ++failures;
    }
}

ir::ExprPtr lit(std::int64_t value) {
    return ir::make_literal(value);
}
ir::ExprPtr text(const std::string& value) {
    return ir::make_literal(value);
}
ir::ExprPtr ref(const std::string& name) {
    return ir::make_ref(name);
}
ir::ExprPtr bin(const std::string& op, ir::ExprPtr a, ir::ExprPtr b) {
    return ir::make_binary(op, std::move(a), std::move(b));
}

template<typename... Items> ir::ExprPtr list_of(Items&&... items) {
    std::vector<ir::ExprPtr> values;
    values.reserve(sizeof...(items));
    (values.push_back(std::forward<Items>(items)), ...);
    return ir::make_array(std::move(values));
}

ir::Action set(const std::string& target, ir::ExprPtr value) {
    ir::Action action;
    action.kind = ir::ActionKind::Set;
    action.target = target;
    action.value = std::move(value);
    return action;
}

// `setX((v) => v + amount)`: only the updater form accumulates over a loop, because a plain read
// names the value the handler started with (state-updates-v1).
ir::Action add(const std::string& target, ir::ExprPtr amount) {
    ir::Action action = set(target, bin("+", ref("v"), std::move(amount)));
    action.item = "v";
    return action;
}

ir::Action jump(ir::ActionKind kind) {
    ir::Action action;
    action.kind = kind;
    return action;
}

ir::Action jump(const std::string& word, ir::ExprPtr guard) {
    ir::Action action;
    action.kind = word == "break" ? ir::ActionKind::Break : ir::ActionKind::Continue;
    action.guard = std::move(guard);
    return action;
}

// One move-only action in a list (an initializer list would copy).
std::vector<ir::Action> one(ir::Action action) {
    std::vector<ir::Action> list;
    list.push_back(std::move(action));
    return list;
}

ir::Action if_do(ir::ExprPtr condition, std::vector<ir::Action> then_actions) {
    ir::Action action;
    action.kind = ir::ActionKind::If;
    action.guard = std::move(condition);
    action.then_actions = std::move(then_actions);
    return action;
}

ir::Action loop(const std::string& item, ir::ExprPtr source, std::vector<ir::Action> body) {
    ir::Action action;
    action.kind = ir::ActionKind::ForEach;
    action.item = item;
    action.value = std::move(source);
    action.then_actions = std::move(body);
    return action;
}

eval::Scope base_scope() {
    eval::Scope scope;
    scope["state::n"] = eval::Value::of_int(0);
    scope["state::hits"] = eval::Value::of_int(0);
    scope["state::items"] = eval::Value::of_list({eval::Value::of_int(1), eval::Value::of_int(2),
                                                  eval::Value::of_int(3), eval::Value::of_int(4)});
    scope["state::label"] = eval::Value::of_string("start");
    return scope;
}

bool int_cell(const eval::Scope& scope, const std::string& name, std::int32_t want) {
    const auto found = scope.find(name);
    return found != scope.end() && found->second.as_int() != nullptr &&
           *found->second.as_int() == want;
}

bool text_cell(const eval::Scope& scope, const std::string& name, const std::string& want) {
    const auto found = scope.find(name);
    return found != scope.end() && found->second.as_string() != nullptr &&
           *found->second.as_string() == want;
}

eval::Scope run_ok(const std::vector<ir::Action>& actions, const std::string& what) {
    eval::Evaluator ev;
    eval::Scope scope = base_scope();
    const auto done = ev.run(actions, scope);
    check(done.has_value(), what + (done ? "" : ": " + done.error().message));
    return scope;
}

void test_break_skips_remaining_items() {
    std::vector<ir::Action> body;
    body.push_back(if_do(bin("==", ref("x"), lit(3)), one(jump(ir::ActionKind::Break))));
    body.push_back(add("state::n", ref("x")));
    const auto scope =
        run_ok(one(loop("x", ref("state::items"), std::move(body))), "a guarded break runs");
    check(int_cell(scope, "state::n", 3), "break at 3 keeps only 1 + 2");
}

void test_continue_skips_rest_of_iteration() {
    std::vector<ir::Action> body;
    body.push_back(if_do(bin("==", ref("x"), lit(2)), one(jump(ir::ActionKind::Continue))));
    body.push_back(add("state::n", ref("x")));
    const auto scope =
        run_ok(one(loop("x", ref("state::items"), std::move(body))), "a guarded continue runs");
    check(int_cell(scope, "state::n", 8), "continue at 2 keeps 1 + 3 + 4");
}

void test_break_after_partial_writes_keeps_them() {
    // A break is not an error path: the setter calls before it stay (copy-on-success rollback
    // discards a refused handler, never a completed one).
    std::vector<ir::Action> body;
    body.push_back(set("state::label", text("seen")));
    body.push_back(jump(ir::ActionKind::Break));
    body.push_back(set("state::label", text("unseen")));
    const auto scope =
        run_ok(one(loop("x", ref("state::items"), std::move(body))), "an unconditional break runs");
    check(text_cell(scope, "state::label", "seen"), "the write before the break stays");
}

void test_guarded_jump_action() {
    // The `guard && break`-shaped action: the jump carries its guard and fires only when it holds.
    std::vector<ir::Action> body;
    body.push_back(jump("break", bin(">", ref("x"), lit(2))));
    body.push_back(add("state::n", ref("x")));
    const auto scope =
        run_ok(one(loop("x", ref("state::items"), std::move(body))), "a guarded break action runs");
    check(int_cell(scope, "state::n", 3), "the guarded break fires at 3");
}

void test_nested_loops_bind_innermost() {
    // The inner break leaves only the inner loop; the outer iteration continues.
    std::vector<ir::Action> inner;
    inner.push_back(if_do(bin("==", ref("y"), lit(2)), one(jump(ir::ActionKind::Break))));
    inner.push_back(add("state::n", lit(1)));
    std::vector<ir::Action> outer;
    outer.push_back(loop("y", ref("state::items"), std::move(inner)));
    outer.push_back(add("state::hits", lit(1)));
    const auto scope =
        run_ok(one(loop("x", ref("state::items"), std::move(outer))), "nested loops run");
    check(int_cell(scope, "state::n", 4), "the inner break fires once per outer item");
    check(int_cell(scope, "state::hits", 4), "the outer loop walked all four items");
}

void test_early_return_stops_handler() {
    std::vector<ir::Action> actions;
    actions.push_back(set("state::n", lit(1)));
    actions.push_back(if_do(bin("==", ref("state::n"), lit(0)), one(jump(ir::ActionKind::Return))));
    actions.push_back(set("state::n", lit(2)));
    const auto scope = run_ok(actions, "a guarded early return runs");
    check(int_cell(scope, "state::n", 1), "the return kept the first write and skipped the rest");
}

void test_return_inside_loop_leaves_handler() {
    std::vector<ir::Action> body;
    body.push_back(if_do(bin("==", ref("x"), lit(2)), one(jump(ir::ActionKind::Return))));
    body.push_back(add("state::n", ref("x")));
    std::vector<ir::Action> actions;
    actions.push_back(loop("x", ref("state::items"), std::move(body)));
    actions.push_back(set("state::label", text("after")));
    const auto scope = run_ok(actions, "a return inside a loop runs");
    check(int_cell(scope, "state::n", 1), "the return stopped the walk at 2");
    check(text_cell(scope, "state::label", "start"), "the statement after the loop never ran");
}

void test_budget_charges_per_iteration_with_jumps() {
    std::vector<ir::Action> body;
    body.push_back(jump(ir::ActionKind::Continue));
    body.push_back(set("state::n", lit(9)));
    eval::Evaluator ev;
    ev.set_budget({0, 8});
    eval::Scope scope = base_scope();
    const std::vector<ir::Action> actions = one(loop("x", ref("state::items"), std::move(body)));
    const auto done = ev.run(actions, scope);
    check(done.has_value(), "four continued iterations fit the budget");
    check(ev.steps() == 4, "one step per iteration, jump or not");
    check(int_cell(scope, "state::n", 0), "continue skipped every write");
}

void test_budget_refusal_leaves_no_copy_back() {
    // The session pattern: run against a copied scope, publish only on success. A mid-loop
    // refusal (here the iteration charge spends the last step) discards every write.
    std::vector<ir::Action> body;
    body.push_back(add("state::n", ref("x")));
    eval::Evaluator ev;
    ev.set_budget({0, 3});
    eval::Scope live = base_scope();
    eval::Scope work = live;
    const std::vector<ir::Action> actions = one(loop("x", ref("state::items"), std::move(body)));
    const auto done = ev.run(actions, work);
    check(!done && done.error().code == "TESSERA_IR_EVAL_BUDGET", "the budget refuses the walk");
    if (done) {
        for (auto& [key, value] : live) {
            value = work[key];
        }
    }
    check(int_cell(live, "state::n", 0), "no partial write survives a refused handler");
}

void test_unabsorbed_jump_is_malformed() {
    eval::Evaluator ev;
    eval::Scope scope = base_scope();
    const std::vector<ir::Action> actions = one(jump(ir::ActionKind::Break));
    const auto done = ev.run(actions, scope);
    check(!done && done.error().code == "TESSERA_IR_EVAL_MALFORMED",
          "a break with no loop is malformed IR");
    check(int_cell(scope, "state::n", 0), "the malformed handler wrote nothing");
}

void test_list_source_spot_check() {
    // A derived source (slice/filter) is the codegen/evaluator shared snapshot rule; the loop
    // over it charges per kept element as before.
    (void)list_of(lit(1), lit(2));
    eval::Evaluator ev;
    eval::Scope scope = base_scope();
    std::vector<ir::Action> body;
    body.push_back(add("state::n", ref("x")));
    ir::Action walk =
        loop("x", ir::make_list_filter(ref("state::items"), "x", bin(">", ref("x"), lit(2))),
             std::move(body));
    std::vector<ir::Action> actions;
    actions.push_back(std::move(walk));
    const auto done = ev.run(actions, scope);
    check(done.has_value(), "a filtered walk runs");
    check(int_cell(scope, "state::n", 7), "the filtered walk summed 3 + 4");
}

} // namespace

int main() {
    test_break_skips_remaining_items();
    test_continue_skips_rest_of_iteration();
    test_break_after_partial_writes_keeps_them();
    test_guarded_jump_action();
    test_nested_loops_bind_innermost();
    test_early_return_stops_handler();
    test_return_inside_loop_leaves_handler();
    test_budget_charges_per_iteration_with_jumps();
    test_budget_refusal_leaves_no_copy_back();
    test_unabsorbed_jump_is_malformed();
    test_list_source_spot_check();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "ir_eval_handler_control tests passed\n";
    return 0;
}