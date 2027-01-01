// SPDX-License-Identifier: MIT

// The `Call` expression kind of `emit_expr` (builtin functions, string methods, numeric
// conversions), split out of `emit_expr.cpp` at its size budget.

#include "core/emit_common.hpp"
#include "emit_expr.hpp"
#include "emit_expr_calls.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"
#include "value_ops.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

ExprEmission fail(std::string message) {
    return ExprEmission{"", std::move(message)};
}

} // namespace

ExprEmission emit_call_expr(const ir::Expr& expr, const ir::Component& component,
                            const LocalBindings& locals, std::span<const ir::RecordType> records) {
    static constexpr std::pair<std::string_view, std::string_view> kCalls[] = {
        {"min", "std::min"},     {"max", "std::max"},     {"clamp", "std::clamp"},
        {"abs", "std::abs"},     {"floor", "std::floor"}, {"ceil", "std::ceil"},
        {"round", "std::round"},
    };
    if (is_map_call(expr, component)) {
        return emit_map_call(expr, component, locals, records);
    }
    if (expr.id == "formatNumber") {
        return fail("`formatNumber` needs the string/format runtime, deferred");
    }
    // `length` (issue #1250): a string counts code points, a list its elements; both forms are
    // `tessera::ui::length_of` in `list_ops.hpp`, which the header include walk admits. The
    // receiver's declared type picks the instantiation, so a `string` prop and a `list<T>`
    // state go to different overloads without naming the type here.
    if (expr.id == "length") {
        if (expr.operands.size() != 1 || !expr.operands[0]) {
            return fail("`length` takes one argument");
        }
        if (std::string entries = slot_entries_count(*expr.operands[0], component);
            !entries.empty()) {
            return ExprEmission{std::move(entries), {}}; // ADR-131/134: `panels.length`
        }
        ExprEmission receiver = emit_expr(*expr.operands[0], component, locals, records);
        if (!receiver.error.empty()) {
            return receiver;
        }
        return ExprEmission{"tessera::ui::length_of(" + receiver.text + ")", {}};
    }
    // Issue #1884: `Math.max(...values)` / `Math.min(...values)` emit the list helpers.
    if (expr.id == "maxOf" || expr.id == "minOf") {
        if (expr.operands.size() != 1 || !expr.operands[0]) {
            return fail("`" + expr.id + "` takes one list argument");
        }
        ExprEmission list = emit_expr(*expr.operands[0], component, locals, records);
        if (!list.error.empty()) {
            return list;
        }
        return ExprEmission{
            (expr.id == "maxOf" ? "tessera::ui::max_of_list(" : "tessera::ui::min_of_list(") +
                list.text + ")",
            {}};
    }
    // Issue #1884: `regexTest(pattern, text)` emits the bounded matcher shared with the evaluator.
    if (expr.id == "regexTest") {
        if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
            return fail("`regexTest` takes a pattern and a text");
        }
        ExprEmission pattern = emit_expr(*expr.operands[0], component, locals, records);
        if (!pattern.error.empty()) {
            return pattern;
        }
        ExprEmission text = emit_expr(*expr.operands[1], component, locals, records);
        if (!text.error.empty()) {
            return text;
        }
        return ExprEmission{"tessera::ui::regex_test(" + pattern.text + ", " + text.text + ")", {}};
    }
    // Issue #1625: `compare(a, b)` is the total order of `list.sort`, shared with the
    // evaluator's rule through `compare_values`.
    if (expr.id == "compare") {
        if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
            return fail("`compare` takes two arguments");
        }
        ExprEmission left = emit_expr(*expr.operands[0], component, locals, records);
        if (!left.error.empty()) {
            return left;
        }
        ExprEmission right = emit_expr(*expr.operands[1], component, locals, records);
        if (!right.error.empty()) {
            return right;
        }
        return ExprEmission{"tessera::ui::compare_values(" + left.text + ", " + right.text + ")",
                            {}};
    }
    if (expr.id == "qrPath") {
        if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
            return fail("`qrPath` takes a value and a correction level");
        }
        ExprEmission value = emit_expr(*expr.operands[0], component, locals, records);
        if (!value.error.empty()) {
            return value;
        }
        ExprEmission level = emit_expr(*expr.operands[1], component, locals, records);
        if (!level.error.empty()) {
            return level;
        }
        return ExprEmission{"tessera::ui::qr_path(" + value.text + ", " + level.text + ")", {}};
    }
    // ADR-066 item 3: the total string methods, emitted as the same helpers the evaluator uses
    // so the two agree byte for byte. Each takes its receiver as the first argument.
    if (expr.id == "trim" || expr.id == "toUpperCase" || expr.id == "toLowerCase" ||
        expr.id == "startsWith" || expr.id == "endsWith" || expr.id == "includes" ||
        expr.id == "slice" || expr.id == "toFixed" || expr.id == "unique") {
        std::string args;
        for (std::size_t i = 0; i < expr.operands.size(); ++i) {
            if (!expr.operands[i]) {
                return fail("`" + expr.id + "` has a missing argument");
            }
            ExprEmission arg = emit_expr(*expr.operands[i], component, locals, records);
            if (!arg.error.empty()) {
                return arg;
            }
            args += (i == 0 ? "" : ", ") + arg.text;
        }
        return ExprEmission{(expr.id == "unique" ? "tessera::ui::unique_list("
                                                 : "tessera::ui::string_" + expr.id + "(") +
                                args + ")",
                            {}};
    }
    if (expr.id == "hexToHsv" || expr.id == "hsvToHex") {
        const bool to_hex = expr.id == "hsvToHex";
        if (expr.operands.size() != (to_hex ? 4U : 2U)) {
            return fail("`" + expr.id + "` has the wrong argument count");
        }
        std::string args;
        for (std::size_t i = 0; i < expr.operands.size(); ++i) {
            if (!expr.operands[i]) {
                return fail("`" + expr.id + "` has a missing argument");
            }
            ExprEmission arg = emit_expr(*expr.operands[i], component, locals, records);
            if (!arg.error.empty()) {
                return arg;
            }
            args += (i == 0 ? "" : ", ") + arg.text;
        }
        return ExprEmission{
            (to_hex ? "tessera::ui::hsv_to_hex(" : "tessera::ui::hex_to_hsv(") + args + ")", {}};
    }
    if (expr.id == "parseIntOr" || expr.id == "parseFloatOr") {
        // Issue #803: the strict whole-string parse. The fallback's C++ type decides which
        // instantiation is called, which is also why the IR validator requires the fallback
        // to be the matching type — an `int` fallback with a `float` parse would silently
        // truncate here.
        if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
            return fail("`" + expr.id + "` takes a string and a fallback");
        }
        ExprEmission text = emit_expr(*expr.operands[0], component, locals, records);
        if (!text.error.empty()) {
            return text;
        }
        ExprEmission fallback = emit_expr(*expr.operands[1], component, locals, records);
        if (!fallback.error.empty()) {
            return fallback;
        }
        return ExprEmission{
            "tessera::ui::parse_number_or(" + text.text + ", " + fallback.text + ")", {}};
    }
    // Issue #1887 slice 5a: `int32_t(x)`, `double(x)` ... are the explicit numeric conversions,
    // a C++ `static_cast` to the table's spelling. A float to integer cast truncates toward
    // zero and is undefined in C++ for NaN and out-of-range values, as in the specification.
    if (const std::optional<ir::NumericType> target = ir::find_numeric_type(expr.id)) {
        if (expr.operands.size() != 1 || !expr.operands[0]) {
            return fail("the conversion `" + expr.id + "` takes one argument");
        }
        ExprEmission value = emit_expr(*expr.operands[0], component, locals, records);
        if (!value.error.empty()) {
            return value;
        }
        return ExprEmission{"static_cast<" + std::string(target->cpp) + ">(" + value.text + ")",
                            {}};
    }
    if (expr.id == "toInt" || expr.id == "toFloat") {
        if (expr.operands.size() != 1 || !expr.operands[0]) {
            return fail("`" + expr.id + "` takes one argument");
        }
        ExprEmission value = emit_expr(*expr.operands[0], component, locals, records);
        if (!value.error.empty()) {
            return value;
        }
        return ExprEmission{(expr.id == "toInt" ? "static_cast<int>(" : "static_cast<double>(") +
                                value.text + ")",
                            {}};
    }
    std::string_view callee;
    for (const auto& [name, cpp] : kCalls) {
        if (expr.id == name) {
            callee = cpp;
            break;
        }
    }
    if (callee.empty()) {
        return fail("unsupported function `" + expr.id + "`; no C++ spelling in this slice");
    }
    // `std::min`, `std::max` and `std::clamp` take one type. A JSX number may be a C++ `float` (an
    // event field), `double` (a literal or a cell) or an integer, so any floating operand puts the
    // whole call in `double`.
    const bool floating = (expr.id == "min" || expr.id == "max" || expr.id == "clamp") &&
                          std::ranges::any_of(expr.operands, [&](const ir::ExprPtr& operand) {
                              if (!operand) {
                                  return false;
                              }
                              const std::string type =
                                  expr_ir_type_string(*operand, component, records, locals);
                              return type == "float" || type == "double";
                          });
    std::string text = std::string(callee) + "(";
    for (std::size_t i = 0; i < expr.operands.size(); ++i) {
        if (!expr.operands[i]) {
            return fail("a call argument is missing");
        }
        ExprEmission arg = emit_expr(*expr.operands[i], component, locals, records);
        if (!arg.error.empty()) {
            return arg;
        }
        if (i != 0) {
            text += ", ";
        }
        text += floating ? "static_cast<double>(" + arg.text + ")" : arg.text;
    }
    text += ")";
    return ExprEmission{std::move(text), {}};
}

ExprEmission emit_resource_ref(const std::string& id, const ir::Component& component) {
    const std::size_t dot = id.find('.');
    const std::string member = dot == std::string::npos ? "" : id.substr(dot + 1);
    std::string stem = member_name(id.substr(0, dot));
    stem.pop_back();
    if (member == "status") {
        return ExprEmission{"std::string(" + stem + "_status())", {}};
    }
    // `.error` is the text of the last failure, a string for every resource.
    if (member == "error") {
        return ExprEmission{"std::string(" + stem + "_state().error)", {}};
    }
    if (member == "data" || member.rfind("data.", 0) == 0) {
        for (const ir::Resource& resource : component.resources) {
            if (resource.id != id.substr(0, dot) || resource.type.empty()) {
                continue;
            }
            const bool scalar = resource.type == "int" || ir::is_floating_type(resource.type) ||
                                resource.type == "bool" || resource.type == "string";
            if (!scalar) {
                // A list, record or optional (issue #1525): the typed accessor returns it in
                // place (empty before the first publish); a dotted read is a member of the
                // generated aggregate.
                return ExprEmission{stem + "_data()" + member.substr(4), {}};
            }
            if (member != "data") {
                break;
            }
            if (resource.type == "string") {
                return ExprEmission{"std::string(" + stem + "_state().text)", {}};
            }
            if (resource.type == "bool") {
                return ExprEmission{"(" + stem + "_state().number != 0.0)", {}};
            }
            if (resource.type == "int") {
                return ExprEmission{"static_cast<std::int64_t>(" + stem + "_state().number)", {}};
            }
            return ExprEmission{stem + "_state().number", {}};
        }
    }
    return ExprEmission{"", "`" + id +
                                "` is not generated: `.data` needs the resource's `type` (the "
                                "service method's declared return type)"};
}

} // namespace tessera::compiler::codegen::internal
