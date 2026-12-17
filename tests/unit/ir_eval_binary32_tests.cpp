// SPDX-License-Identifier: MIT

// A `float` cell is 32 bit (#1887 slice 3b): the evaluator rounds every store into a cell marked
// binary32, and leaves an unmarked (`double`) cell at full precision.

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/action.hpp"
#include "tessera/compiler/ir/expr.hpp"

#include <iostream>
#include <utility>
#include <vector>

namespace {

namespace eval = tessera::compiler::eval;
namespace ir = tessera::compiler::ir;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        ++failures;
    }
}

ir::Action set_to(const char* target, double value) {
    ir::Action action;
    action.kind = ir::ActionKind::Set;
    action.target = target;
    action.value = ir::make_literal(value);
    return action;
}

void test_store_rounds_a_float_cell_only() {
    eval::Evaluator evaluator;
    evaluator.mark_binary32("state::f");
    eval::Scope scope;
    scope["state::f"] = eval::Value::of_float(0.0);
    scope["state::d"] = eval::Value::of_float(0.0);
    std::vector<ir::Action> actions;
    actions.push_back(set_to("state::f", 0.1));
    actions.push_back(set_to("state::d", 0.1));
    const auto ran = evaluator.run(actions, scope);
    check(ran.has_value(), "the actions run");
    const double* narrowed = scope["state::f"].as_float();
    const double* wide = scope["state::d"].as_float();
    check(narrowed != nullptr && *narrowed == static_cast<double>(0.1F),
          "a float cell holds the nearest binary32 of 0.1");
    check(narrowed != nullptr && *narrowed != 0.1, "and that is not the binary64 0.1");
    check(wide != nullptr && *wide == 0.1, "a double cell keeps binary64");
}

void test_rounding_helper() {
    check(eval::Evaluator::round_to_binary32(16777217.0) == 16777216.0,
          "2^24 + 1 is not representable in binary32 and ties to even");
    check(eval::Evaluator::round_to_binary32(0.5) == 0.5, "an exact value is unchanged");
}

} // namespace

int main() {
    test_store_rounds_a_float_cell_only();
    test_rounding_helper();
    return failures == 0 ? 0 : 1;
}
