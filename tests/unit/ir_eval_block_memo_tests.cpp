// SPDX-License-Identifier: MIT
//
// Issue #1533 slice D: the folded block-memo expression in the evaluator. The front-end fold
// (`parser_memo.cpp`) lowers a pure `if`/`else` memo body to one conditional expression, so the
// evaluator sees an ordinary value expression: the taken branch's value, guard chains in order,
// and no budget step charged for a plain read or a taken conditional — exactly what the
// expression-body memo it folds to would cost. These cases build the IR the fold produces and
// evaluate it over `state::n`.

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/testing/err_stream.hpp"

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
        tessera::testing::err() << "ir_eval_block_memo: " << message << "\n";
        ++failures;
    }
}

ir::ExprPtr lit(std::int64_t value) {
    return ir::make_literal(value);
}
ir::ExprPtr ref(const std::string& name) {
    return ir::make_ref(name);
}
ir::ExprPtr bin(const std::string& op, ir::ExprPtr a, ir::ExprPtr b) {
    return ir::make_binary(op, std::move(a), std::move(b));
}
ir::ExprPtr cond(ir::ExprPtr test, ir::ExprPtr then_value, ir::ExprPtr else_value) {
    return ir::make_conditional(std::move(test), std::move(then_value), std::move(else_value));
}

// `n > 5 ? n * 2 : n + 1` — the fold of `if (n > 5) { return n * 2; } else { return n + 1; }`.
ir::ExprPtr folded_if_else() {
    return cond(bin(">", ref("state::n"), lit(5)), bin("*", ref("state::n"), lit(2)),
                bin("+", ref("state::n"), lit(1)));
}

// `n < 0 ? -1 : (n > 10 ? 99 : n)` — the fold of two guards over a final `return n;`.
ir::ExprPtr folded_guards() {
    return cond(
        bin("<", ref("state::n"), lit(0)),
        [](ir::ExprPtr one) {
            auto negated = ir::make_unary("-", std::move(one));
            return negated;
        }(lit(1)),
        cond(bin(">", ref("state::n"), lit(10)), lit(99), ref("state::n")));
}

eval::Scope scope_with_n(std::int64_t value) {
    eval::Scope scope;
    scope.emplace("state::n", eval::Value::of_int(static_cast<std::int32_t>(value)));
    return scope;
}

void check_value(const ir::Expr& expr, std::int64_t n, std::int64_t expected,
                 const std::string& message) {
    eval::Evaluator evaluator;
    const auto result = evaluator.evaluate(expr, scope_with_n(n));
    check(result.has_value(), message + " evaluates");
    if (!result) {
        return;
    }
    const std::int32_t* value = result->as_int();
    check(value != nullptr && *value == expected,
          message + " is " + std::to_string(expected) + " for n=" + std::to_string(n));
}

void test_if_else_selects_per_branch() {
    const ir::ExprPtr folded = folded_if_else();
    check_value(*folded, 10, 20, "the then branch doubles");
    check_value(*folded, 2, 3, "the else branch increments");
    check_value(*folded, 5, 6, "the boundary takes the else branch");
}

void test_guard_chain_selects_in_order() {
    const ir::ExprPtr folded = folded_guards();
    check_value(*folded, -3, -1, "the first guard wins below zero");
    check_value(*folded, 42, 99, "the second guard wins above ten");
    check_value(*folded, 7, 7, "the tail value survives between the guards");
}

void test_branch_local_reads_the_shared_value() {
    // `const base = n + 100; if (base > 105) { const lifted = base * 2; return lifted; }
    // return base;` folds to `(n + 100) > 105 ? (n + 100) * 2 : n + 100`.
    const auto folded = cond(bin(">", bin("+", ref("state::n"), lit(100)), lit(105)),
                             bin("*", bin("+", ref("state::n"), lit(100)), lit(2)),
                             bin("+", ref("state::n"), lit(100)));
    check_value(*folded, 10, 220, "the branch local folds to the shared value, doubled");
    check_value(*folded, 1, 101, "the fall-through reads the shared value");
}

void test_folded_memo_charges_no_step_for_a_read() {
    // A folded memo is a plain local read inline: evaluating it charges nothing, so its cost is
    // the folded expression's cost alone (a stored `set` or a list element charges one step;
    // a conditional over refs charges none).
    eval::Evaluator evaluator;
    evaluator.set_budget(eval::Evaluator::Budget{0, 1});
    const ir::ExprPtr folded = folded_if_else();
    const auto result = evaluator.evaluate(*folded, scope_with_n(10));
    check(result.has_value(), "a folded memo evaluates under a one-step budget");
    check(evaluator.steps() == 0, "a folded memo read charges no budget step");
    const ir::ExprPtr guarded = folded_guards();
    const auto guarded_result = evaluator.evaluate(*guarded, scope_with_n(-1));
    check(guarded_result.has_value(), "a guard chain evaluates under the same budget");
    check(evaluator.steps() == 0, "a guard chain charges no budget step");
}

} // namespace

int main() {
    test_if_else_selects_per_branch();
    test_guard_chain_selects_in_order();
    test_branch_local_reads_the_shared_value();
    test_folded_memo_charges_no_step_for_a_read();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "ir_eval_block_memo: ok\n";
    return 0;
}
