// SPDX-License-Identifier: MIT
//
// Issue #1625: the evaluator's `list.sort()` forms. Split from ir_eval_tests.cpp (source-size
// limit). The order is stable, strings order byte-wise and the source list is never mutated.

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/expr.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace eval = tessera::compiler::eval;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "ir_eval_list_sort: " << message << "\n";
    }
    return condition;
}

ir::ExprPtr lit(std::int64_t value) {
    return ir::make_literal(value);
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
ir::ExprPtr call(const std::string& name, ir::ExprPtr a) {
    std::vector<ir::ExprPtr> args;
    args.push_back(std::move(a));
    return ir::make_call(name, std::move(args));
}
ir::ExprPtr call(const std::string& name, ir::ExprPtr a, ir::ExprPtr b) {
    std::vector<ir::ExprPtr> args;
    args.push_back(std::move(a));
    args.push_back(std::move(b));
    return ir::make_call(name, std::move(args));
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

bool fails(const ir::ExprPtr& expr, const std::string& code, const std::string& what) {
    const auto value = run(expr);
    return expect(!value && value.error().code == code, what);
}

bool sort_forms() {
    bool ok =
        is_int_list(ir::make_list_sort(list_of(lit(3), lit(1), lit(2)), "default", "", "", nullptr),
                    {1, 2, 3}, "default sort of ints");
    ok = is_text_list(ir::make_list_sort(list_of(text("b"), text("a"), text("c")), "default", "",
                                         "", nullptr),
                      {"a", "b", "c"}, "default sort of strings is byte-wise") &&
         ok;
    // Stability: equal keys keep their input order.
    ok = is_text_list(ir::make_list_sort(list_of(text("bb"), text("a"), text("cc"), text("d")),
                                         "key", "x", "", call("length", ir::make_ref("x"))),
                      {"a", "d", "bb", "cc"}, "sortBy keeps equal keys in input order") &&
         ok;
    ok = is_int_list(ir::make_list_sort(list_of(lit(3), lit(1), lit(2)), "less", "a", "b",
                                        bin("<", ir::make_ref("a"), ir::make_ref("b"))),
                     {1, 2, 3}, "a less comparator sorts") &&
         ok;
    ok = fails(ir::make_list_sort(list_of(lit(1), text("a")), "default", "", "", nullptr),
               "TESSERA_IR_EVAL_TYPE", "a mixed list is not orderable") &&
         ok;
    ok = fails(ir::make_list_sort(list_of(lit(1), lit(2)), "less", "a", "b", lit(1)),
               "TESSERA_IR_EVAL_TYPE", "a comparator must be a bool") &&
         ok;
    // thenBy is nested stable sorts: the outer key is primary. [12,11,22,21] sorted by tens then
    // units is [11,21,12,22].
    ok = is_int_list(ir::make_list_sort(
                         ir::make_list_sort(list_of(lit(12), lit(11), lit(22), lit(21)), "key", "y",
                                            "", bin("/", ir::make_ref("y"), lit(10))),
                         "key", "x", "", bin("%", ir::make_ref("x"), lit(10))),
                     {11, 21, 12, 22}, "thenBy is the secondary key") &&
         ok;
    // compare is the order the sort uses.
    ok = is_int(call("compare", lit(1), lit(2)), -1, "compare numbers") && ok;
    ok = is_int(call("compare", lit(2), lit(1)), 1, "compare numbers") && ok;
    ok = is_int(call("compare", lit(1), lit(1)), 0, "compare equal numbers") && ok;
    ok = is_int(call("compare", text("b"), text("a")), 1, "compare strings byte-wise") && ok;
    ok = is_int(call("compare", lit(true), lit(false)), 1, "compare bools") && ok;
    ok = fails(call("compare", lit(1), text("a")), "TESSERA_IR_EVAL_TYPE",
               "compare needs one orderable kind") &&
         ok;
    return ok;
}

} // namespace

int main() {
    return sort_forms() ? 0 : 1;
}
