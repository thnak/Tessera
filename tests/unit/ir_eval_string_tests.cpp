// SPDX-License-Identifier: MIT
//
// The IR evaluator's total string predicates (docs/specs/ir-v1-expr.md section 4.2): `startsWith`
// (ADR-066 item 3) and `includes`/`endsWith` (ADR-100), the pieces of a typing filter. Generated
// C++
// (`tessera::ui::string_*`, list_ops.hpp) must agree with these values. Split out of
// ir_eval_tests.cpp, which sits at the source-size limit.

#include "tessera/testing/err_stream.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/expr.hpp"

#include <string>
#include <utility>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace eval = tessera::compiler::eval;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "ir_eval_string: " << message << "\n";
        ++failures;
    }
}

ir::ExprPtr text(const std::string& value) {
    return ir::make_literal(value);
}

ir::ExprPtr call(const std::string& name, ir::ExprPtr a, ir::ExprPtr b) {
    std::vector<ir::ExprPtr> args;
    args.push_back(std::move(a));
    args.push_back(std::move(b));
    return ir::make_call(name, std::move(args));
}

void is_bool(const ir::ExprPtr& expr, bool want, const std::string& what) {
    eval::Evaluator ev;
    const auto value = ev.evaluate(*expr, {});
    expect(value && value->as_bool() != nullptr && *value->as_bool() == want, what);
}

void fails(const ir::ExprPtr& expr, const std::string& code, const std::string& what) {
    eval::Evaluator ev;
    const auto value = ev.evaluate(*expr, {});
    expect(!value && value.error().code == code, what);
}

} // namespace

int main() {
    is_bool(call("startsWith", text("Banana"), text("Ban")), true, "startsWith matches");
    is_bool(call("includes", text("Banana"), text("nan")), true, "includes finds a part");
    is_bool(call("includes", text("Banana"), text("")), true, "the empty part is included");
    is_bool(call("includes", text("Banana"), text("NAN")), false, "includes is case-sensitive");
    is_bool(call("includes", text("Banana"), text("xyz")), false, "a missing part is not included");
    // ADR-111: the list form is element membership.
    {
        const auto strings = [] {
            std::vector<ir::ExprPtr> items;
            items.push_back(text("a"));
            items.push_back(text("b"));
            return ir::make_array(std::move(items));
        };
        is_bool(call("includes", strings(), text("b")), true, "a list includes a member");
        is_bool(call("includes", strings(), text("B")), false, "list membership is exact");
        is_bool(call("includes", ir::make_array({}), text("a")), false, "an empty list has none");
        const auto numbers = [] {
            std::vector<ir::ExprPtr> items;
            items.push_back(ir::make_literal(std::int64_t{1}));
            items.push_back(ir::make_literal(2.5));
            return ir::make_array(std::move(items));
        };
        is_bool(call("includes", numbers(), ir::make_literal(2.5)), true, "a float member");
        is_bool(call("includes", numbers(), ir::make_literal(std::int64_t{1})), true,
                "an int member");
        is_bool(call("includes", numbers(), ir::make_literal(std::int64_t{3})), false,
                "a non-member");
    }
    is_bool(call("endsWith", text("report.pdf"), text(".pdf")), true, "endsWith matches");
    is_bool(call("endsWith", text("pdf"), text("report.pdf")), false,
            "a longer suffix never matches");
    {
        std::vector<ir::ExprPtr> one;
        one.push_back(text("a"));
        fails(ir::make_call("includes", std::move(one)), "TESSERA_IR_EVAL_ARITY",
              "includes takes two");
    }
    fails(call("endsWith", ir::make_literal(std::int64_t{1}), text("a")), "TESSERA_IR_EVAL_TYPE",
          "endsWith needs strings");
    {
        // The typing filter of a ComboBox: includes(toLowerCase(label), toLowerCase(query)).
        std::vector<ir::ExprPtr> label;
        label.push_back(text("Hoi An"));
        std::vector<ir::ExprPtr> query;
        query.push_back(text("HOI"));
        is_bool(call("includes", ir::make_call("toLowerCase", std::move(label)),
                     ir::make_call("toLowerCase", std::move(query))),
                true, "a case-insensitive match is includes over two toLowerCase");
    }
    return failures == 0 ? 0 : 1;
}
