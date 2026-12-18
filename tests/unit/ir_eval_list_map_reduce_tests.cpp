// SPDX-License-Identifier: MIT
//
// Issue #1533: the evaluator's value forms of `.map` and `.reduce` (`listMap`/`listReduce`).
// The element and fold expressions run once per element with their bindings in a nested scope;
// an empty list maps to empty and reduces to its initial value; one element evaluation is one
// budget step, so a budget spent mid-map refuses the whole value and no setter stores it.

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace eval = tessera::compiler::eval;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "ir_eval_list_map_reduce: " << message << "\n";
    }
    return condition;
}

ir::ExprPtr lit(int value) {
    return ir::make_literal(std::int64_t{value});
}
ir::ExprPtr text(const std::string& value) {
    return ir::make_literal(value);
}
ir::ExprPtr bin(const std::string& op, ir::ExprPtr a, ir::ExprPtr b) {
    return ir::make_binary(op, std::move(a), std::move(b));
}
ir::ExprPtr ref(const std::string& name) {
    return ir::make_ref(name);
}

// A list literal from individual expressions: an initializer list cannot hold move-only ExprPtrs.
template<typename... Items> ir::ExprPtr list_of(Items&&... items) {
    std::vector<ir::ExprPtr> values;
    values.reserve(sizeof...(items));
    (values.push_back(std::forward<Items>(items)), ...);
    return ir::make_array(std::move(values));
}

std::expected<eval::Value, eval::EvalError> run(const ir::ExprPtr& expr) {
    eval::Evaluator ev;
    return ev.evaluate(*expr, {});
}

bool is_int_list(const ir::ExprPtr& expr, const std::vector<std::int32_t>& want,
                 const std::string& what) {
    const auto value = run(expr);
    if (!value || value->as_list() == nullptr) {
        return expect(false, what + " (not a list)");
    }
    const eval::List& got = *value->as_list();
    if (got.size() != want.size()) {
        return expect(false, what + " (size " + std::to_string(got.size()) + ")");
    }
    for (std::size_t i = 0; i < want.size(); ++i) {
        if (got[i].as_int() == nullptr || *got[i].as_int() != want[i]) {
            return expect(false, what + " (element " + std::to_string(i) + ")");
        }
    }
    return true;
}

bool is_text_list(const ir::ExprPtr& expr, const std::vector<std::string>& want,
                  const std::string& what) {
    const auto value = run(expr);
    if (!value || value->as_list() == nullptr) {
        return expect(false, what + " (not a list)");
    }
    const eval::List& got = *value->as_list();
    if (got.size() != want.size()) {
        return expect(false, what + " (size " + std::to_string(got.size()) + ")");
    }
    for (std::size_t i = 0; i < want.size(); ++i) {
        if (got[i].as_string() == nullptr || *got[i].as_string() != want[i]) {
            return expect(false, what + " (element " + std::to_string(i) + ")");
        }
    }
    return true;
}

bool is_int(const ir::ExprPtr& expr, std::int32_t want, const std::string& what) {
    const auto value = run(expr);
    return expect(value && value->as_int() != nullptr && *value->as_int() == want, what);
}

bool is_text(const ir::ExprPtr& expr, const std::string& want, const std::string& what) {
    const auto value = run(expr);
    return expect(value && value->as_string() != nullptr && *value->as_string() == want, what);
}

bool fails(const ir::ExprPtr& expr, const std::string& code, const std::string& what) {
    const auto value = run(expr);
    return expect(!value && value.error().code == code, what);
}

bool map_forms() {
    bool ok = true;
    // Identity and transform.
    ok = is_int_list(ir::make_list_map(list_of(lit(1), lit(2), lit(3)), "x", "",
                                       bin("+", ref("x"), lit(10))),
                     {11, 12, 13}, "map transforms each element") &&
         ok;
    ok = is_text_list(ir::make_list_map(list_of(text("a"), text("b")), "x", "",
                                        bin("+", ref("x"), text("!"))),
                      {"a!", "b!"}, "map over strings concatenates") &&
         ok;
    // The index binding is the element's position.
    ok = is_int_list(ir::make_list_map(list_of(text("a"), text("b"), text("c")), "x", "i",
                                       bin("+", ref("i"), lit(100))),
                     {100, 101, 102}, "map binds the index") &&
         ok;
    // An empty list maps to an empty list.
    ok = is_int_list(ir::make_list_map(list_of(), "x", "", ref("x")), {}, "map of an empty list") &&
         ok;
    // A non-list receiver is a named type error, like a filter's.
    ok = fails(ir::make_list_map(lit(1), "x", "", ref("x")), "TESSERA_IR_EVAL_TYPE",
               "map needs a list") &&
         ok;
    // A missing binding is malformed, never a silent default.
    ok = fails(ir::make_list_map(list_of(lit(1)), "", "", lit(1)), "TESSERA_IR_EVAL_MALFORMED",
               "map needs an item name") &&
         ok;
    return ok;
}

bool reduce_forms() {
    bool ok = true;
    ok = is_int(ir::make_list_reduce(list_of(lit(1), lit(2), lit(3)), "sum", "x", lit(0),
                                     bin("+", ref("sum"), ref("x"))),
                6, "reduce sums with the initial value") &&
         ok;
    // An empty list reduces to its initial value (the initial argument is required).
    ok =
        is_int(ir::make_list_reduce(list_of(), "sum", "x", lit(42), bin("+", ref("sum"), ref("x"))),
               42, "reduce of an empty list is the initial value") &&
        ok;
    // A string join fold: the accumulator's type need not be the element's.
    ok = is_text(ir::make_list_reduce(list_of(text("a"), text("b")), "acc", "x", text(""),
                                      bin("+", bin("+", ref("acc"), ref("x")), text(","))),
                 "a,b,", "reduce folds strings") &&
         ok;
    ok = fails(ir::make_list_reduce(lit(1), "a", "x", lit(0), ref("a")), "TESSERA_IR_EVAL_TYPE",
               "reduce needs a list") &&
         ok;
    ok = fails(ir::make_list_reduce(list_of(lit(1)), "a", "a", lit(0), ref("a")),
               "TESSERA_IR_EVAL_MALFORMED", "reduce needs distinct acc and item names") &&
         ok;
    return ok;
}

bool find_index_forms() {
    bool ok = true;
    ok = is_int(ir::make_list_find_index(list_of(lit(1), lit(2), lit(3)), "x", "",
                                         bin("==", ref("x"), lit(2))),
                1, "findIndex returns the matching index") &&
         ok;
    ok = is_int(ir::make_list_find_index(list_of(), "x", "", bin("==", ref("x"), lit(1))), -1,
                "findIndex of an empty list is -1") &&
         ok;
    ok = is_int(ir::make_list_find_index(list_of(lit(1), lit(2), lit(3)), "x", "",
                                         bin("==", ref("x"), lit(9))),
                -1, "findIndex without a match is -1") &&
         ok;
    ok = is_int(ir::make_list_find_index(list_of(text("a"), text("b"), text("c")), "x", "i",
                                         bin("==", ref("i"), lit(2))),
                2, "findIndex binds the index") &&
         ok;
    ok = fails(ir::make_list_find_index(lit(1), "x", "", lit(true)), "TESSERA_IR_EVAL_TYPE",
               "findIndex needs a list") &&
         ok;
    ok = fails(ir::make_list_find_index(list_of(lit(1)), "", "", lit(true)),
               "TESSERA_IR_EVAL_MALFORMED", "findIndex needs an item name") &&
         ok;
    ok = fails(ir::make_list_find_index(list_of(lit(1)), "x", "", ref("x")), "TESSERA_IR_EVAL_TYPE",
               "findIndex predicate must be a bool") &&
         ok;
    return ok;
}

bool is_float(const ir::ExprPtr& expr, double want, const std::string& what) {
    const auto value = run(expr);
    return expect(value && value->as_float() != nullptr && *value->as_float() == want, what);
}

ir::ExprPtr aggregate(const std::string& name, ir::ExprPtr list) {
    std::vector<ir::ExprPtr> args;
    args.push_back(std::move(list));
    return ir::make_call(name, std::move(args));
}

bool extremum_forms() {
    bool ok = true;
    ok = is_int(aggregate("maxOf", list_of(lit(3), lit(9), lit(4))), 9,
                "maxOf returns the largest int") &&
         ok;
    ok = is_int(aggregate("minOf", list_of(lit(3), lit(9), lit(4))), 3,
                "minOf returns the smallest int") &&
         ok;
    ok = is_float(aggregate("maxOf", list_of(ir::make_literal(1.5), ir::make_literal(2.0))), 2.0,
                  "maxOf returns the largest float") &&
         ok;
    ok = is_float(aggregate("minOf", list_of(ir::make_literal(1.5), ir::make_literal(2.0))), 1.5,
                  "minOf returns the smallest float") &&
         ok;
    ok = is_int(aggregate("maxOf", list_of()), 0, "maxOf of an empty list is int zero") && ok;
    ok = is_float(aggregate("maxOf",
                            list_of(ir::make_literal(1.0),
                                    ir::make_literal(std::numeric_limits<double>::quiet_NaN()))),
                  1.0, "maxOf lets the non-NaN operand win") &&
         ok;
    ok = fails(aggregate("maxOf", lit(1)), "TESSERA_IR_EVAL_TYPE", "maxOf needs a list") && ok;
    ok = fails(aggregate("minOf", list_of(text("a"))), "TESSERA_IR_EVAL_TYPE",
               "minOf needs numeric elements") &&
         ok;
    return ok;
}

bool chained_forms() {
    // filter -> map -> reduce: keep even numbers, double them, sum.
    ir::ExprPtr filtered = ir::make_list_filter(list_of(lit(1), lit(2), lit(3), lit(4)), "x",
                                                bin("==", bin("%", ref("x"), lit(2)), lit(0)));
    ir::ExprPtr mapped =
        ir::make_list_map(std::move(filtered), "x", "", bin("*", ref("x"), lit(2)));
    ir::ExprPtr sum = ir::make_list_reduce(std::move(mapped), "total", "x", lit(0),
                                           bin("+", ref("total"), ref("x")));
    return is_int(sum, 12, "filter then map then reduce");
}

// The budget: one element evaluation is one step, so a budget of 2 refuses a 3-element map
// mid-fold — and because the error discards the partial list, a handler that stores the map
// never runs its setter.
bool budget_refuses_the_whole_value() {
    bool ok = true;
    eval::Evaluator ev;
    ev.set_budget({.max_steps = 2});
    ev.reset_steps();
    ir::ExprPtr mapped =
        ir::make_list_map(list_of(lit(1), lit(2), lit(3)), "x", "", bin("+", ref("x"), lit(1)));
    const auto value = ev.evaluate(*mapped, {});
    ok = expect(!value && value.error().code == "TESSERA_IR_EVAL_BUDGET",
                "a spent budget refuses a mid-map fold") &&
         ok;

    // The handler form: `setItems(rows.map(...))` under the same budget stores nothing.
    eval::Evaluator handler;
    handler.set_budget({.max_steps = 2});
    handler.reset_steps();
    ir::Action set;
    set.kind = ir::ActionKind::Set;
    set.target = "state::items";
    set.value =
        ir::make_list_map(list_of(lit(1), lit(2), lit(3)), "x", "", bin("+", ref("x"), lit(1)));
    eval::Scope scope;
    scope["state::items"] = eval::Value::of_list({eval::Value::of_int(9)});
    const auto ran = handler.run(std::span<const ir::Action>(&set, 1), scope);
    const eval::Value& stored = scope.at("state::items");
    const eval::List* items = stored.as_list();
    ok = expect(!ran && ran.error().code == "TESSERA_IR_EVAL_BUDGET" && items != nullptr &&
                    items->size() == 1 && items->at(0).as_int() != nullptr &&
                    *items->at(0).as_int() == 9,
                "a budget spent mid-map stores nothing (the setter never runs)") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = map_forms();
    ok = reduce_forms() && ok;
    ok = find_index_forms() && ok;
    ok = extremum_forms() && ok;
    ok = chained_forms() && ok;
    ok = budget_refuses_the_whole_value() && ok;
    return ok ? 0 : 1;
}
