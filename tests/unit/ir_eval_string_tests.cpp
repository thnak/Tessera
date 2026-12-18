// SPDX-License-Identifier: MIT
//
// The IR evaluator's total string predicates (docs/specs/ir-v1-expr.md section 4.2): `startsWith`
// (ADR-066 item 3) and `includes`/`endsWith` (ADR-100), the pieces of a typing filter. Generated
// C++
// (`tessera::ui::string_*`, list_ops.hpp) must agree with these values. Split out of
// ir_eval_tests.cpp, which sits at the source-size limit.

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/list_ops.hpp"

#include <cstdint>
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

void is_string(const ir::ExprPtr& expr, const std::string& want, const std::string& what) {
    eval::Evaluator ev;
    const auto value = ev.evaluate(*expr, {});
    expect(value && value->as_string() != nullptr && *value->as_string() == want, what);
}

} // namespace

void test_regex_test_semantics() {
    is_bool(call("regexTest", text("^[\\w.-]+:\\d{1,5}$"), text("host-1:8080")), true,
            "the host:port pattern matches");
    is_bool(call("regexTest", text("^[\\w.-]+:\\d{1,5}$"), text("host:123456")), false,
            "too many digits fails the bound");
    is_bool(call("regexTest", text("^[a-z]+$"), text("hello")), true, "anchored pattern matches");
    is_bool(call("regexTest", text("^[a-z]+$"), text("Hello")), false, "case is significant");
    is_bool(call("regexTest", text("^[a-z]+$"), text("abc1")), false, "whole anchor rejects tail");
    is_bool(call("regexTest", text("b|c"), text("xxcxx")), true, "alternation searches anywhere");
    is_bool(call("regexTest", text("a{2,3}"), text("aaaa")), true, "bounded repeat matches a run");
    is_bool(call("regexTest", text("\\d+"), text("id 42")), true, "digit shorthand");
    is_bool(call("regexTest", text("a.b"), text("a\nb")), false, "dot excludes newline");
    is_bool(call("regexTest", text("[^a]"), text("aa")), false, "negated class");
    is_bool(call("regexTest", text("(?:" + std::string("ab") + ")+"), text("ababx")), true,
            "non-capturing group repeats");
    fails(call("regexTest", text("a"), ir::make_literal(std::int64_t{1})), "TESSERA_IR_EVAL_TYPE",
          "a non-string text is a type error");
    {
        std::vector<ir::ExprPtr> one;
        one.push_back(text("a"));
        fails(ir::make_call("regexTest", std::move(one)), "TESSERA_IR_EVAL_ARITY",
              "regexTest needs two arguments");
    }
    expect(tessera::ui::regex_valid("^[\\w.-]+:\\d{1,5}$"), "the subset pattern is valid");
    expect(!tessera::ui::regex_valid("(?=a)"), "lookahead is rejected");
    expect(!tessera::ui::regex_valid("a{2,1}"), "an inverted repetition bound is rejected");
    expect(!tessera::ui::regex_valid(std::string(257, 'a')), "the pattern cap rejects a long one");
    // A pathological nested repetition still terminates under the named step cap.
    (void)tessera::ui::regex_test("(a*)*b", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaac");
    expect(true, "a nested quantifier completes under the step cap");
}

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
    // ADR-066 item 3: the string form of `slice` is byte-based (`text.size()` in
    // `string_slice`), unlike JavaScript's UTF-16 code units, and the evaluator and the
    // generated helper agree byte for byte. A slice that lands inside a multi-byte character
    // returns the raw bytes, so the divergence is pinned, not smoothed over: "héllo" is
    // `h` + 2 bytes for é + `llo`, and `[0, 2)` keeps the first byte of é only.
    {
        const auto slice = [](const std::string& value, std::int64_t start, bool has_end,
                              std::int64_t end) {
            std::vector<ir::ExprPtr> args;
            args.push_back(text(value));
            args.push_back(ir::make_literal(start));
            if (has_end) {
                args.push_back(ir::make_literal(end));
            }
            return ir::make_call("slice", std::move(args));
        };
        is_string(slice("4821", 0, true, 2), "48", "slice keeps [start, end)");
        is_string(slice("4821", 2, false, 0), "21", "slice to the end without an end bound");
        is_string(slice("héllo", 0, true, 2), "h\xC3", "slice counts bytes, not code points");
        expect(tessera::ui::string_slice("héllo", 0, 2) == "h\xC3",
               "the generated helper slices bytes too");
        expect(tessera::ui::string_slice("héllo", 0, 3) == std::string("h\xC3\xA9"),
               "a byte slice on a character boundary keeps the whole character");
        // Bounds clamp to the text, as JavaScript does (negative counts from the end there;
        // here `slice_bounds` clamps negatives to zero, and that is the pinned rule).
        is_string(slice("4821", -3, true, 2), "48", "a negative start clamps to zero");
        is_string(slice("4821", 0, true, -1), "", "a negative end clamps to the start");
        is_string(slice("4821", 3, true, 99), "1", "an oversized end clamps to the size");
        is_string(slice("4821", 99, false, 0), "", "an oversized start clamps to the size");
        expect(tessera::ui::string_slice("4821", -3, 2) == "48",
               "the generated helper clamps a negative start to zero");
        expect(tessera::ui::string_slice("4821", 0, -1).empty(),
               "the generated helper clamps a negative end to the start");
    }
    test_regex_test_semantics();
    return failures == 0 ? 0 : 1;
}
