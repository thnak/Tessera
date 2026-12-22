// SPDX-License-Identifier: MIT
//
// ADR-140 section 5 (#1802): the Evaluator::Budget contract (steps, value bytes, depth), on by
// default for interpreted units. Deterministic: a fixed action list and fixed expressions, no
// clock or randomness; the refusal codes and messages are asserted exactly.

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/action.hpp"
#include "tessera/compiler/ir/expr.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace eval = tessera::compiler::eval;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "ir_eval_budget: " << message << "\n";
    }
    return condition;
}

ir::Action set_action(const std::string& target, ir::ExprPtr value) {
    ir::Action action;
    action.kind = ir::ActionKind::Set;
    action.target = target;
    action.value = std::move(value);
    return action;
}

std::vector<ir::Action> one(ir::Action action) {
    std::vector<ir::Action> actions;
    actions.push_back(std::move(action));
    return actions;
}

ir::ExprPtr nested_unary(std::size_t wrappers) {
    ir::ExprPtr expr = ir::make_literal(std::int64_t{1});
    for (std::size_t i = 0; i < wrappers; ++i) {
        expr = ir::make_unary("-", std::move(expr));
    }
    return expr;
}

bool default_contract() {
    eval::Evaluator ev;
    bool ok = expect(ev.budget().max_value_bytes == eval::Evaluator::kDefaultMaxValueBytes &&
                         ev.budget().max_steps == eval::Evaluator::kDefaultMaxSteps &&
                         ev.budget().max_depth == eval::Evaluator::kDefaultMaxDepth,
                     "the default budget is the contract: bytes, steps and depth");
    ok = expect(ev.budget().max_value_bytes == 64u * 1024 && ev.budget().max_steps == 10000 &&
                    ev.budget().max_depth == 128,
                "the contract defaults are 64 KiB, 10,000 steps and depth 128") &&
         ok;

    // The default value cap is live without any set_budget call.
    eval::Scope scope{{"state::s", eval::Value::of_string("x")}};
    const std::string allowed(eval::Evaluator::kDefaultMaxValueBytes - 100, 'a');
    const std::string refused(eval::Evaluator::kDefaultMaxValueBytes + 100, 'b');
    eval::Evaluator fits;
    const std::vector<ir::Action> store_allowed =
        one(set_action("state::s", ir::make_literal(allowed)));
    const auto stored = fits.run(store_allowed, scope);
    ok = expect(stored.has_value(), "a value inside the default byte cap stores") && ok;
    eval::Evaluator too_big;
    const std::vector<ir::Action> store_refused =
        one(set_action("state::s", ir::make_literal(refused)));
    const auto stopped = too_big.run(store_refused, scope);
    ok = expect(!stopped && stopped.error().code == "TESSERA_IR_EVAL_BUDGET" &&
                    stopped.error().message ==
                        "`state::s` would hold more bytes than the budget allows",
                "the default byte cap refuses an oversized store with its exact diagnostic") &&
         ok;
    ok = expect(scope.at("state::s").as_string() != nullptr &&
                    *scope.at("state::s").as_string() == allowed,
                "a refused store leaves the cell at its previous value") &&
         ok;

    // The default step cap is live: the 10,001st set is refused, and the 10,000th landed.
    std::vector<ir::Action> many;
    many.reserve(eval::Evaluator::kDefaultMaxSteps + 1);
    for (std::size_t i = 1; i <= eval::Evaluator::kDefaultMaxSteps + 1; ++i) {
        many.push_back(set_action("state::n", ir::make_literal(static_cast<std::int64_t>(i))));
    }
    eval::Evaluator steps;
    eval::Scope counter{{"state::n", eval::Value::of_int(0)}};
    const auto spent = steps.run(many, counter);
    ok = expect(!spent && spent.error().code == "TESSERA_IR_EVAL_BUDGET" &&
                    spent.error().message == "the handler ran more steps than the budget allows",
                "the default step cap refuses step 10,001 with its exact diagnostic") &&
         ok;
    ok = expect(steps.steps() == eval::Evaluator::kDefaultMaxSteps + 1 &&
                    counter.at("state::n").as_int() != nullptr &&
                    *counter.at("state::n").as_int() ==
                        static_cast<std::int32_t>(eval::Evaluator::kDefaultMaxSteps),
                "the refused action did not store and the earlier stores stand") &&
         ok;
    steps.reset_steps();
    ok = expect(steps.steps() == 0, "reset_steps starts a fresh handler budget") && ok;

    // The default depth cap is live: 128 wrappers fit, 129 do not.
    eval::Evaluator depth;
    const eval::Scope empty;
    const auto deep_ok = depth.evaluate(*nested_unary(eval::Evaluator::kDefaultMaxDepth), empty);
    ok = expect(deep_ok.has_value(), "a depth-128 expression fits the default depth cap") && ok;
    const auto deep_no =
        depth.evaluate(*nested_unary(eval::Evaluator::kDefaultMaxDepth + 1), empty);
    ok = expect(!deep_no && deep_no.error().code == "TESSERA_IR_EVAL_DEPTH" &&
                    deep_no.error().message == "the expression nests deeper than the budget allows",
                "the default depth cap refuses depth 129 with its exact diagnostic") &&
         ok;
    return ok;
}

bool configured_caps() {
    eval::Evaluator ev;
    ev.set_budget({.max_value_bytes = 64, .max_steps = 8, .max_depth = 4});
    bool ok = expect(ev.budget().max_value_bytes == 64 && ev.budget().max_steps == 8 &&
                         ev.budget().max_depth == 4,
                     "budget() reports the installed contract");

    // A string of 4 characters counts 16 bytes of overhead + 4 text = 20: two of them in a list
    // count 16 + 20 + 20 = 56 <= 64; two 10-character strings count 16 + 26 + 26 = 68 > 64.
    const auto list_of = [](std::string first, std::string second) {
        std::vector<ir::ExprPtr> items;
        items.push_back(ir::make_literal(std::move(first)));
        items.push_back(ir::make_literal(std::move(second)));
        return ir::make_array(std::move(items));
    };
    eval::Scope list_scope{{"state::v", eval::Value::of_list({})}};
    const auto small = ev.run(one(set_action("state::v", list_of("abcd", "efgh"))), list_scope);
    ok = expect(small.has_value(), "a recursively counted list of 56 bytes fits a 64-byte cap") &&
         ok;
    eval::Scope big_scope{{"state::v", eval::Value::of_list({})}};
    const auto big =
        ev.run(one(set_action("state::v", list_of("0123456789", "abcdefghij"))), big_scope);
    ok =
        expect(!big && big.error().code == "TESSERA_IR_EVAL_BUDGET" &&
                   big.error().message == "`state::v` would hold more bytes than the budget allows",
               "a recursively counted list over the cap is refused") &&
        ok;
    ok = expect(big_scope.at("state::v").as_list() != nullptr &&
                    big_scope.at("state::v").as_list()->empty(),
                "the refused list store leaves the cell empty") &&
         ok;

    // A record counts its type name, member names and nested values recursively.
    const auto record_expr = [](ir::ExprPtr field) {
        std::vector<ir::RecordField> fields;
        fields.push_back(ir::RecordField{"a", std::move(field)});
        return ir::make_record("T", std::move(fields));
    };
    eval::Scope record_scope{{"state::v", eval::Value::of_record(eval::Record{})}};
    const auto record_ok =
        ev.run(one(set_action("state::v", record_expr(ir::make_literal(std::string("abcd"))))),
               record_scope);
    ok = expect(record_ok.has_value(), "a record inside the byte cap stores") && ok;
    const auto record_no =
        ev.run(one(set_action("state::v", record_expr(ir::make_literal(std::string(60, 'r'))))),
               record_scope);
    ok = expect(!record_no && record_no.error().code == "TESSERA_IR_EVAL_BUDGET",
                "a record field over the byte cap is refused") &&
         ok;

    // Depth: a chain of 4 wrappers has its leaf at depth 4 (fits), 5 at depth 5 (refused).
    const eval::Scope empty;
    ok = expect(ev.evaluate(*nested_unary(4), empty).has_value(), "depth 4 fits a depth-4 cap") &&
         ok;
    const auto too_deep = ev.evaluate(*nested_unary(5), empty);
    ok =
        expect(!too_deep && too_deep.error().code == "TESSERA_IR_EVAL_DEPTH" &&
                   too_deep.error().message == "the expression nests deeper than the budget allows",
               "depth 5 is refused by the depth cap") &&
        ok;

    // Steps: three sets fit an 8-step cap; 9 refills would not.
    eval::Scope scope{{"state::n", eval::Value::of_int(0)}};
    std::vector<ir::Action> actions;
    for (int i = 1; i <= 9; ++i) {
        actions.push_back(set_action("state::n", ir::make_literal(std::int64_t{i})));
    }
    // Reset steps first: the two map stores above already charged two steps.
    ev.reset_steps();
    const auto nine = ev.run(actions, scope);
    ok = expect(!nine && nine.error().code == "TESSERA_IR_EVAL_BUDGET" && ev.steps() == 9,
                "the step cap counts the store that crosses it") &&
         ok;
    ok = expect(scope.at("state::n").as_int() != nullptr && *scope.at("state::n").as_int() == 8,
                "the eight earlier stores stood and the ninth did not") &&
         ok;
    return ok;
}

bool unlimited_and_zero_fields() {
    eval::Evaluator ev;
    ev.set_budget(eval::Evaluator::Budget::unlimited());
    bool ok = expect(ev.budget().max_value_bytes == 0 && ev.budget().max_steps == 0 &&
                         ev.budget().max_depth == 0,
                     "unlimited() clears every cap");
    eval::Scope scope{{"state::s", eval::Value::of_string("")}};
    const std::string large(200000, 'u');
    ok = expect(ev.run(one(set_action("state::s", ir::make_literal(large))), scope).has_value(),
                "unlimited() stores a value far past the default byte cap") &&
         ok;
    const eval::Scope empty;
    ok = expect(ev.evaluate(*nested_unary(200), empty).has_value(),
                "unlimited() disables the depth cap up to the fixed safety cap") &&
         ok;
    const auto fixed = ev.evaluate(*nested_unary(eval::Evaluator::kMaxDepth + 1), empty);
    ok =
        expect(!fixed && fixed.error().code == "TESSERA_IR_EVAL_DEPTH" &&
                   fixed.error().message == "the expression nests deeper than the evaluator allows",
               "the fixed kMaxDepth safety cap still refuses deeper nesting") &&
        ok;

    // A zero field disables that one cap and leaves the other defaults live.
    eval::Evaluator partial;
    partial.set_budget({.max_depth = 0});
    ok = expect(partial.evaluate(*nested_unary(200), empty).has_value(),
                "a zero depth cap disables the depth budget") &&
         ok;
    eval::Scope too_big{{"state::s", eval::Value::of_string("x")}};
    const auto refused = partial.run(
        one(set_action("state::s", ir::make_literal(std::string(70000, 'z')))), too_big);
    ok = expect(!refused && refused.error().code == "TESSERA_IR_EVAL_BUDGET",
                "the default byte cap stays live when only depth is disabled") &&
         ok;
    return ok;
}

bool diagnostics_are_repeatable() {
    eval::Evaluator ev;
    ev.set_budget({.max_value_bytes = 64, .max_steps = 100});
    eval::Scope scope{{"state::s", eval::Value::of_string("x")}};
    const std::vector<ir::Action> action =
        one(set_action("state::s", ir::make_literal(std::string(80, 'd'))));
    const auto first = ev.run(action, scope);
    const auto second = ev.run(action, scope);
    bool ok = expect(!first && !second, "both over-cap stores are refused");
    ok = expect(first.error().code == second.error().code &&
                    first.error().message == second.error().message &&
                    first.error().code == "TESSERA_IR_EVAL_BUDGET",
                "the budget diagnostic is identical on every run") &&
         ok;
    ok = expect(ev.steps() == 2 && scope.at("state::s").as_string() != nullptr &&
                    *scope.at("state::s").as_string() == "x",
                "each refused run charges its step and neither writes") &&
         ok;
    return ok;
}

// The total cap (WorkMeter): `reset_steps()` starts a new expression budget and leaves the meter
// alone, two evaluators can share one meter, and a spent meter refuses everything after it.
bool a_work_meter_spans_expressions() {
    const ir::ExprPtr text = ir::make_ref("state::s");
    const eval::Scope scope{{"state::s", eval::Value::of_string(std::string(8 * 1024, 'x'))}};
    eval::WorkMeter meter{.limit = 20};
    eval::Evaluator first;
    eval::Evaluator second;
    first.set_work_meter(&meter);
    second.set_work_meter(&meter);
    bool ok = expect(first.evaluate(*text, scope).has_value() && meter.used == 9,
                     "one node plus eight copied kilobytes are nine units");
    first.reset_steps();
    ok = expect(second.evaluate(*text, scope).has_value() && meter.used == 18,
                "the meter adds up over evaluators and resets") &&
         ok;
    const auto refused = first.evaluate(*text, scope);
    ok = expect(!refused && refused.error().code == "TESSERA_IR_EVAL_BUDGET" && meter.spent(),
                "the evaluation that passes the limit is refused") &&
         ok;
    ok = expect(!second.evaluate(*ir::make_literal(std::int64_t{1}), scope),
                "a spent meter refuses the cheapest expression too") &&
         ok;
    second.set_work_meter(nullptr);
    return expect(second.evaluate(*text, scope).has_value(),
                  "without a meter nothing is refused") &&
           ok;
}

} // namespace

int main() {
    bool ok = default_contract();
    ok = configured_caps() && ok;
    ok = unlimited_and_zero_fields() && ok;
    ok = diagnostics_are_repeatable() && ok;
    ok = a_work_meter_spans_expressions() && ok;
    if (!ok) {
        return 1;
    }
    std::cout << "ir_eval_budget tests passed\n";
    return 0;
}
