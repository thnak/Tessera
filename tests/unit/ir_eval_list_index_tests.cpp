// SPDX-License-Identifier: MIT
//
// Issue #1610 (ADR-134): the evaluator's `listIndex`, which the design-time preview runs. An index
// in range reads the element (then its member path); outside the list it reads the fallback, which
// runs only then; a changed list in the scope is read afresh. The read never fails on a range.

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <expected>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace eval = tessera::compiler::eval;

int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        ++g_failures;
        tessera::testing::err() << "ir_eval_list_index: " << message << "\n";
    }
}

ir::ExprPtr lit(int value) {
    return ir::make_literal(std::int64_t{value});
}
ir::ExprPtr text(const std::string& value) {
    return ir::make_literal(value);
}

template<typename... Items> ir::ExprPtr list_of(Items&&... items) {
    std::vector<ir::ExprPtr> values;
    values.reserve(sizeof...(items));
    (values.push_back(std::forward<Items>(items)), ...);
    return ir::make_array(std::move(values));
}

ir::ExprPtr row(const std::string& label, int n) {
    std::vector<ir::RecordField> fields;
    fields.push_back({"label", text(label)});
    std::vector<ir::RecordField> inner;
    inner.push_back({"n", lit(n)});
    fields.push_back({"inner", ir::make_record("Inner", std::move(inner))});
    return ir::make_record("Row", std::move(fields));
}

std::expected<eval::Value, eval::EvalError> run(const ir::ExprPtr& expr,
                                                const eval::Scope& scope = {}) {
    eval::Evaluator ev;
    return ev.evaluate(*expr, scope);
}

std::string text_of(const std::expected<eval::Value, eval::EvalError>& value) {
    if (!value) {
        return "<error " + value.error().code + ">";
    }
    const std::string* got = value->as_string();
    return got != nullptr ? *got : "<not a string>";
}

int int_of(const std::expected<eval::Value, eval::EvalError>& value) {
    const std::int32_t* got = value ? value->as_int() : nullptr;
    return got != nullptr ? *got : -9999;
}

void test_range() {
    const auto names = [] { return list_of(text("a"), text("b"), text("c")); };
    expect(text_of(run(ir::make_list_index(names(), lit(0), text("")))) == "a", "index 0 reads a");
    expect(text_of(run(ir::make_list_index(names(), lit(2), text("")))) == "c", "the last index");
    expect(text_of(run(ir::make_list_index(names(), lit(3), text("-")))) == "-",
           "one past the end reads the fallback");
    expect(text_of(run(ir::make_list_index(names(), lit(-1), text("-")))) == "-",
           "a negative index reads the fallback");
    expect(text_of(run(ir::make_list_index(list_of(), lit(0), text("")))) == "",
           "an empty list reads the zero fallback");
}

void test_path() {
    const auto rows = [] { return list_of(row("a", 1), row("b", 2)); };
    expect(text_of(run(ir::make_list_index(rows(), lit(1), text(""), "label"))) == "b",
           "a member path reads the element's member");
    expect(int_of(run(ir::make_list_index(rows(), lit(0), lit(0), "inner.n"))) == 1,
           "a nested path walks records");
    expect(int_of(run(ir::make_list_index(rows(), lit(5), lit(7), "inner.n"))) == 7,
           "out of range the path is not walked; the fallback is the result");
    const auto missing = run(ir::make_list_index(rows(), lit(0), text(""), "nope"));
    expect(!missing && missing.error().code == "TESSERA_IR_EVAL_UNKNOWN_REF",
           "an unknown member is an evaluation error, not a silent zero");
}

void test_fallback_is_lazy() {
    // The fallback reads an unbound ref, which fails only when it runs.
    const auto in_range =
        run(ir::make_list_index(list_of(text("x")), lit(0), ir::make_ref("state::missing")));
    expect(in_range && text_of(in_range) == "x", "in range the fallback never runs");
    const auto out =
        run(ir::make_list_index(list_of(text("x")), lit(1), ir::make_ref("state::missing")));
    expect(!out, "out of range the fallback runs (and its error surfaces)");
}

void test_scope_changes() {
    const ir::ExprPtr read =
        ir::make_list_index(ir::make_ref("state::names"), ir::make_ref("state::at"), text("none"));
    eval::Scope scope;
    scope["state::names"] =
        eval::Value::of_list(eval::List{eval::Value::of_string("p"), eval::Value::of_string("q")});
    scope["state::at"] = eval::Value::of_int(1);
    expect(text_of(run(read, scope)) == "q", "a scope list is read at the scope index");
    scope["state::names"] = eval::Value::of_list(eval::List{eval::Value::of_string("p")});
    expect(text_of(run(read, scope)) == "none", "a shrunk list reads the fallback");
    scope["state::names"] =
        eval::Value::of_list(eval::List{eval::Value::of_string("p"), eval::Value::of_string("r")});
    expect(text_of(run(read, scope)) == "r", "a replaced list is read afresh");
}

void test_type_errors() {
    const auto not_list = run(ir::make_list_index(text("abc"), lit(0), text("")));
    expect(!not_list && not_list.error().code == "TESSERA_IR_EVAL_TYPE", "a non-list receiver");
    const auto not_int = run(ir::make_list_index(list_of(text("a")), text("0"), text("")));
    expect(!not_int && not_int.error().code == "TESSERA_IR_EVAL_TYPE", "a non-int index");
}

} // namespace

int main() {
    test_range();
    test_path();
    test_fallback_is_lazy();
    test_scope_changes();
    test_type_errors();
    if (g_failures != 0) {
        tessera::testing::err() << "ir_eval_list_index: " << g_failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "ir_eval_list_index: ok\n";
    return 0;
}
