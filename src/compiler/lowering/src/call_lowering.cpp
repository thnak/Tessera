// SPDX-License-Identifier: MIT

// Call lowering: the pure functions of docs/specs/ir-v1.md section 4.2, named without a namespace,
// and the pure methods of ADR-066 item 3 (`filter`, `slice` on a list; the total string methods),
// plus the list sort forms of issue #1625.

#include "expression_lowering_internal.hpp"
#include "stdlib_lowering.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kUnsupported = "TESSERA_IR_UNSUPPORTED";
constexpr std::string_view kMalformed = "TESSERA_IR_MALFORMED";

constexpr std::string_view kFunctions[] = {"min", "max", "clamp", "abs", "floor", "ceil", "round",
                                           "toInt", "toFloat", "length", "formatNumber", "compare",
                                           // Issue #803: the strict whole-string parses. Each
                                           // takes a fallback, so they are functions, not
                                           // methods.
                                           "parseIntOr", "parseFloatOr",
                                           // The colour conversions (ir-v1-expr.md 4.2).
                                           "hexToHsv", "hsvToHex",
                                           // The path of a QR symbol (ir-v1-expr.md 4.2).
                                           "qrPath"};

// ADR-066 item 3: the total string methods. Each is total (never throws) and locale-independent, so
// it is a pure function of its receiver and arguments like the numeric ones. `slice` is shared with
// the list form: the receiver's kind decides which IR kind it lowers to (see `slice_receiver_kind`
// below). `includes` and `endsWith` (ADR-100) join `startsWith` as the total string predicates.
constexpr std::string_view kStringMethods[] = {
    "trim", "toUpperCase", "toLowerCase", "startsWith", "endsWith", "includes", "slice", "toFixed"};

// ADR-126: the functions a Stage frame expression adds to the pure set.
constexpr std::string_view kFrameFunctions[] = {"sin", "cos", "tan",        "sqrt",
                                                "pow", "mix", "smoothstep", "mod"};

bool is_pure_function(std::string_view name, bool frame_functions = false) {
    for (const std::string_view function : kFunctions) {
        if (function == name) {
            return true;
        }
    }
    if (frame_functions) {
        for (const std::string_view function : kFrameFunctions) {
            if (function == name) {
                return true;
            }
        }
    }
    return false;
}

bool is_string_method(std::string_view name) {
    for (const std::string_view method : kStringMethods) {
        if (method == name) {
            return true;
        }
    }
    return false;
}

// Whether a written type makes its receiver a string for `slice`: the `string` type itself, an
// `optional<string>` (its `slice` is the string form and the validator owns the optional rule),
// nothing else. A list type is never a string receiver, an unknown type is never guessed, and a
// name the scanner could not resolve keeps the list form below.
bool is_string_type(std::string_view type) {
    return type == "string" || type == "optional<string>";
}

// The receiver kind of a `.slice(...)` call, decided before any lowering of the receiver because
// lowering has no expression type checker beyond the declared subset (`NameResolver::declared_type`
// plus the `props`/`states`/`records` the index lowering threads, issue #1610) and the shape of
// the receiver itself:
//
//   * a declared `string`/`optional<string>` type (a `useState<string>` cell, a prop, an
//     annotated `const`, a `props.x` field) is a string receiver;
//   * a string literal, a template literal, or a `+` with a string side is a string receiver;
//   * a declared `list<...>` type is a list receiver (never guessed the other way);
//   * anything else keeps the list form, so a slice that lowers today lowers byte-identically.
//
// The lowered form is consulted only after this shape pass, by `static_type` (index_lowering.cpp):
// it covers what the shape cannot name (a `props.x` field and the inlined initializer of a `const`
// local, both lowered to a `prop::`/`state::` ref whose declared type is known). An unannotated
// local whose initializer has no declared type either (`const s = <unknown>; s.slice(...)`) keeps
// the list form: the classification follows the binding only through the lowered ref, never by
// guessing a name's type. Codegen and the evaluator already take the string form
// (`tessera::ui::string_slice`); a string receiver routed to the list form would emit
// `slice_list` over a `std::string` and not compile.
enum class SliceReceiver : std::uint8_t { List, String };

bool is_string_shape(const jsx::Expr& expr) {
    switch (expr.kind) {
    case jsx::ExprKind::String:
    case jsx::ExprKind::Template:
        return true;
    case jsx::ExprKind::Call:
        // `s.trim()` and the like return a string; no list method has these names.
        return !expr.operands.empty() && expr.operands[0] &&
               expr.operands[0]->kind == jsx::ExprKind::Member &&
               (expr.operands[0]->text == "trim" || expr.operands[0]->text == "toUpperCase" ||
                expr.operands[0]->text == "toLowerCase" || expr.operands[0]->text == "toFixed");
    case jsx::ExprKind::Binary:
        if (expr.text == "+" && expr.operands.size() == 2 && expr.operands[0] && expr.operands[1]) {
            return is_string_shape(*expr.operands[0]) || is_string_shape(*expr.operands[1]);
        }
        return false;
    default:
        return false;
    }
}

SliceReceiver slice_receiver_kind(const LoweringState& state, const jsx::Expr& receiver) {
    if (is_string_shape(receiver)) {
        return SliceReceiver::String;
    }
    if (receiver.kind == jsx::ExprKind::Identifier || receiver.kind == jsx::ExprKind::Member) {
        const std::string chain = reference_chain(receiver);
        const NameResolver* resolver = resolver_of(state);
        if (!chain.empty() && resolver != nullptr) {
            const std::optional<std::string> declared = resolver->declared_type(chain);
            if (declared && is_string_type(*declared)) {
                return SliceReceiver::String;
            }
        }
    }
    return SliceReceiver::List;
}

// Issue #1884: `Math.max(...values)` / `Math.min(...values)` and their bare `max`/`min` spellings.
// Any other call with a spread argument stays unsupported.
bool has_spread_argument(const jsx::Expr& expr) {
    for (std::size_t i = 1; i < expr.operands.size(); ++i) {
        if (expr.operands[i] && expr.operands[i]->kind == jsx::ExprKind::Spread) {
            return true;
        }
    }
    return false;
}

bool is_extremum_callee(const jsx::Expr& callee) {
    if (callee.text != "max" && callee.text != "min") {
        return false;
    }
    if (callee.kind == jsx::ExprKind::Identifier) {
        return true;
    }
    return callee.kind == jsx::ExprKind::Member && callee.operands.size() == 1 &&
           callee.operands[0] && callee.operands[0]->kind == jsx::ExprKind::Identifier &&
           callee.operands[0]->text == "Math";
}

ir::ExprPtr lower_extremum(LoweringState& state, const jsx::Expr& expr, const jsx::Expr& callee) {
    std::vector<ir::ExprPtr> args;
    if (has_spread_argument(expr)) {
        if (expr.operands.size() != 2 || !expr.operands[1] ||
            expr.operands[1]->kind != jsx::ExprKind::Spread) {
            fail(state, kUnsupported,
                 "`" + std::string(callee.text) +
                     "` takes either ordinary arguments or one spread list argument",
                 expr.span, "write `Math." + std::string(callee.text) + "(...values)`");
            return nullptr;
        }
        const jsx::Expr& spread = *expr.operands[1];
        if (spread.operands.size() != 1 || !spread.operands[0]) {
            fail(state, kMalformed, "a spread argument needs a source", spread.span);
            return nullptr;
        }
        ir::ExprPtr list = lower_expr(state, *spread.operands[0]);
        if (!list) {
            return nullptr;
        }
        args.push_back(std::move(list));
        return ir::make_call(callee.text == "max" ? "maxOf" : "minOf", std::move(args));
    }
    args.reserve(expr.operands.size() - 1);
    for (std::size_t i = 1; i < expr.operands.size(); ++i) {
        if (!expr.operands[i]) {
            fail(state, kMalformed, "a call argument is missing", expr.span);
            return nullptr;
        }
        ir::ExprPtr arg = lower_expr(state, *expr.operands[i]);
        if (!arg) {
            return nullptr;
        }
        args.push_back(std::move(arg));
    }
    return ir::make_call(std::string(callee.text), std::move(args));
}

// Issue #1887 slice 5a: `int32_t(x)`, `double(x)`, `float(x)` ... are the explicit numeric
// conversions, a call named after the target type with exactly one numeric argument. They lower to
// the IR call of the same name, so the validator, the evaluator and codegen read the one table.
ir::ExprPtr lower_numeric_conversion(LoweringState& state, const jsx::Expr& expr,
                                     const jsx::Expr& callee) {
    const std::string& name = callee.text;
    if (state.context.frame_functions) {
        fail(state, kUnsupported,
             "the conversion `" + name + "(...)` is not available in a Stage frame expression",
             callee.span);
        return nullptr;
    }
    if (expr.operands.size() != 2 || !expr.operands[1]) {
        fail(state, kMalformed,
             "the conversion `" + name + "(...)` takes exactly one numeric argument, got " +
                 std::to_string(expr.operands.size() - 1),
             expr.span, "write `" + name + "(value)`");
        return nullptr;
    }
    const jsx::Expr& argument = *expr.operands[1];
    switch (argument.kind) {
    case jsx::ExprKind::String:
    case jsx::ExprKind::Template:
    case jsx::ExprKind::Boolean:
    case jsx::ExprKind::Null:
    case jsx::ExprKind::Array:
    case jsx::ExprKind::Object:
    case jsx::ExprKind::Jsx:
        fail(state, kUnsupported,
             "the conversion `" + name + "(...)` takes a numeric argument; this is not a number",
             argument.span,
             "convert text with parseIntOr(text, fallback) or parseFloatOr(text, fallback)");
        return nullptr;
    default:
        break;
    }
    ir::ExprPtr value = lower_expr(state, argument);
    if (!value) {
        return nullptr;
    }
    // A declared non-numeric type (a string prop, a bool state, a list) is named here; an operand
    // with no declared type is left to the evaluator and the C++ compiler.
    const std::string declared = static_type(state.context, *value);
    if (!declared.empty() && !ir::is_numeric_type(declared)) {
        fail(state, kUnsupported,
             "the conversion `" + name + "(...)` takes a numeric argument, got `" + declared + "`",
             argument.span);
        return nullptr;
    }
    std::vector<ir::ExprPtr> args;
    args.push_back(std::move(value));
    return ir::make_call(name, std::move(args));
}

} // namespace

ir::ExprPtr lower_call(LoweringState& state, const jsx::Expr& expr) {
    if (expr.operands.empty() || !expr.operands[0]) {
        fail(state, kMalformed, "a call needs a callee", expr.span);
        return nullptr;
    }
    const jsx::Expr& callee = *expr.operands[0];
    // ADR-111 item 4: `new Map(...)` and its `.set`/`.delete` chain (map_lowering.cpp).
    if (is_map_builder(expr)) {
        return lower_map_builder(state, expr);
    }
    // ADR-140 section 2 (#1796): user type guards and `Array.isArray` (dynamic_call_lowering.cpp).
    if (std::optional<ir::ExprPtr> dynamic = lower_dynamic_call(state, expr, callee)) {
        return std::move(*dynamic);
    }
    // ADR-140 section 3.3 (#1798): interpreted-tier standard-library calls and their dynamic
    // namespaces/methods (stdlib_lowering.cpp).
    if (std::optional<ir::ExprPtr> lowered = lower_stdlib_call(state, expr, callee)) {
        return std::move(*lowered);
    }
    // Issue #1884: a spread argument is accepted only by the two extremum calls.
    if (has_spread_argument(expr) && !is_extremum_callee(callee)) {
        fail(state, kUnsupported,
             "a spread argument is only supported for `Math.max(...list)` and "
             "`Math.min(...list)`",
             expr.span, "pass the list to `Math.max(...list)` or `Math.min(...list)`");
        return nullptr;
    }
    // ADR-066 item 3: a method call on a receiver. `filter` and `slice` are the list forms; the
    // total string methods are the rest. Anything else stays rejected.
    if (callee.kind == jsx::ExprKind::Member) {
        if (callee.operands.size() != 1 || !callee.operands[0]) {
            fail(state, kMalformed, "a method call needs a receiver", callee.span);
            return nullptr;
        }
        const jsx::Expr& receiver = *callee.operands[0];
        // Issue #1533: `m.keys()`, `set.values()`, `Array.from(set)` (iteration_lowering.cpp).
        if (std::optional<ir::ExprPtr> walked = lower_iteration_call(state, expr, callee)) {
            return std::move(*walked);
        }
        // Issue #1884: `/pattern/.test(text)` -> `regexTest(pattern, text)`. A regex literal is
        // not an IR value, so the receiver must be one and the call must be `.test` with one arg.
        if (callee.text == "test") {
            if (receiver.kind != jsx::ExprKind::Regex) {
                fail(state, kUnsupported,
                     "`.test(...)` is only supported on a regular expression literal", callee.span,
                     "write `/pattern/.test(value)`");
                return nullptr;
            }
            if (expr.operands.size() != 2 || !expr.operands[1]) {
                fail(state, kMalformed, "`/pattern/.test(...)` takes exactly one string argument",
                     expr.span, "write `/pattern/.test(value)`");
                return nullptr;
            }
            ir::ExprPtr text = lower_expr(state, *expr.operands[1]);
            if (!text) {
                return nullptr;
            }
            std::vector<ir::ExprPtr> args;
            args.push_back(ir::make_literal(receiver.text));
            args.push_back(std::move(text));
            return ir::make_call("regexTest", std::move(args));
        }
        if (receiver.kind == jsx::ExprKind::Identifier && receiver.text == "Math" &&
            (callee.text == "max" || callee.text == "min")) {
            return lower_extremum(state, expr, callee);
        }
        if (receiver.kind == jsx::ExprKind::Identifier && receiver.text == "Math" &&
            !state.context.frame_functions) {
            if (auto rounded = lower_math_rounding(state, expr, callee.text)) {
                return std::move(*rounded);
            }
        }
        // ADR-126: `Math.sin(x)` in a Stage frame expression is the frame function `sin`.
        if (state.context.frame_functions && receiver.kind == jsx::ExprKind::Identifier &&
            receiver.text == "Math" && is_pure_function(callee.text, true)) {
            std::vector<ir::ExprPtr> args;
            for (std::size_t i = 1; i < expr.operands.size(); ++i) {
                ir::ExprPtr arg = expr.operands[i] ? lower_expr(state, *expr.operands[i]) : nullptr;
                if (!arg) {
                    if (!expr.operands[i]) {
                        fail(state, kMalformed, "a call argument is missing", expr.span);
                    }
                    return nullptr;
                }
                args.push_back(std::move(arg));
            }
            return ir::make_call(std::string(callee.text), std::move(args));
        }
        if (receiver.kind == jsx::ExprKind::Identifier && receiver.text == "Object" &&
            callee.text == "keys") {
            return lower_object_keys(state, expr);
        }
        if (receiver.kind == jsx::ExprKind::Identifier && receiver.text == "Object" &&
            callee.text == "values") {
            return lower_object_values(state, expr);
        }
        if (receiver.kind == jsx::ExprKind::Identifier && receiver.text == "Object" &&
            callee.text == "entries") {
            fail(state, kUnsupported,
                 "`Object.entries` has no key/value pair list value in V1; only `for (const [k, v] "
                 "of Object.entries(m))` and `Object.entries(m).map(([k, v]) => ...)` over a "
                 "reference are read; `Object.keys` walks the keys",
                 callee.span,
                 "destructure the entry in one of those forms, or walk `Object.keys(m)` and read "
                 "`m[k]`");
            return nullptr;
        }
        // ADR-111 item 4: `map.get(k)`; `map.has(k)` is the `includes` call below, which codegen
        // turns into a map lookup when the receiver is a map.
        if (callee.text == "get") {
            return lower_map_get(state, expr, receiver);
        }
        if (callee.text == "filter") {
            return lower_filter(state, expr, receiver);
        }
        // Issue #1533: the value forms of `.map` and `.reduce`. A render-position `.map` (a JSX
        // element body) never reaches call lowering, and `lower_map` rejects an element body by
        // name when one does. `.reduce` has no render form.
        if (callee.text == "map") {
            return lower_map(state, expr, receiver);
        }
        if (callee.text == "reduce") {
            return lower_reduce(state, expr, receiver);
        }
        if (callee.text == "findIndex") {
            return lower_find_index(state, expr, receiver);
        }
        if (callee.text == "slice") {
            // The receiver's kind decides the IR kind (ADR-066 item 3): a string receiver is the
            // `slice` call (`lower_string_method`), everything else keeps the list form byte for
            // byte. The string bounds clamp like the list bounds, in bytes (`string_slice`).
            if (slice_receiver_kind(state, receiver) == SliceReceiver::String) {
                return lower_string_method(state, expr, receiver);
            }
            if (expr.operands.size() < 2 || expr.operands.size() > 3) {
                // `lower_list_slice` reports the arity; keep its diagnostic untouched.
                return lower_list_slice(state, expr, receiver);
            }
            // The shape pass named no kind: lower the receiver once and read its declared type
            // off the lowered form (`static_type`, issue #1610), which covers a `props.x` field
            // and a `const` local inlined to its initializer's ref. A declared string type here
            // is the string form; anything else (a declared list, an unknown type) is the list
            // form, lowered from this same receiver so its bytes are unchanged.
            ir::ExprPtr base = lower_expr(state, receiver);
            if (!base) {
                return nullptr;
            }
            if (is_string_type(static_type(state.context, *base))) {
                return lower_string_slice_from(state, expr, std::move(base));
            }
            return lower_list_slice_from(state, expr, std::move(base));
        }
        // Issue #1625: `sort()` (default order), `sort((a, b) => less)` and `sortBy(item => key)`.
        if (callee.text == "sort") {
            return lower_sort(state, expr, receiver, false);
        }
        if (callee.text == "sortBy") {
            return lower_sort(state, expr, receiver, true);
        }
        if (callee.text == "thenBy") {
            return lower_then_by(state, expr, receiver);
        }
        // ADR-111 item 4: `set.has(x)` is the list membership test `includes`.
        if (callee.text == "has" && expr.operands.size() == 2 && expr.operands[1]) {
            ir::ExprPtr base = lower_expr(state, receiver);
            ir::ExprPtr element = base ? lower_expr(state, *expr.operands[1]) : nullptr;
            if (!element) {
                return nullptr;
            }
            std::vector<ir::ExprPtr> args;
            args.push_back(std::move(base));
            args.push_back(std::move(element));
            return ir::make_call("includes", std::move(args));
        }
        if (callee.text == "add" || callee.text == "delete" || callee.text == "clear") {
            fail(state, kUnsupported,
                 "`." + callee.text + "` mutates a Set; a Set is a list of unique members here",
                 callee.span,
                 "write a new set: `setSel(new Set([...sel, id]))` or "
                 "`setSel(new Set(sel.filter(v => v !== id)))` (ADR-111 item 4)");
            return nullptr;
        }
        if (is_string_method(callee.text)) {
            return lower_string_method(state, expr, receiver);
        }
        if (state.context.tier == jsx::Tier::Interpreted) {
            // ADR-140 section 3.1 (#1797): `props.render(item)` / `record.fn(item)` invokes a
            // function value held by a prop or record member.
            return lower_function_invoke(state, expr, callee);
        }
        fail(state, kUnsupported,
             "`." + callee.text +
                 "` is not a pure method; V1 accepts `filter`, `map`, `reduce`, `findIndex`, "
                 "`slice`, `trim`, `toUpperCase`, `toLowerCase`, `startsWith`, `endsWith`, "
                 "`includes` and `toFixed` (ir-v1.md section 4.2)",
             callee.span);
        return nullptr;
    }
    if (callee.kind != jsx::ExprKind::Identifier) {
        fail(state, kUnsupported,
             "only a bare pure function name can be called; a method call has no IR form "
             "(ir-v1.md section 4.2)",
             callee.span);
        return nullptr;
    }
    if (expr.boolean && callee.text == "Set") {
        return lower_new_set(state, expr);
    }
    if (callee.text == "tesseraMessage") {
        return lower_message(state, expr);
    }
    if (ir::is_numeric_type(callee.text)) {
        return lower_numeric_conversion(state, expr, callee);
    }
    if ((callee.text == "max" || callee.text == "min") && has_spread_argument(expr)) {
        return lower_extremum(state, expr, callee);
    }
    if (!is_pure_function(callee.text, state.context.frame_functions)) {
        if (state.context.tier == jsx::Tier::Interpreted) {
            // ADR-140 section 3.1 (#1797): `f(x)`, `helper(x)`, `render(x)` invoke a function
            // value (a local closure, a module helper, a prop or a component declaration).
            return lower_function_invoke(state, expr, callee);
        }
        fail(state, kUnsupported,
             "`" + callee.text + "` is not a pure function of ir-v1.md section 4.2", callee.span,
             "call only min, max, clamp, abs, floor, ceil, round, toInt, toFloat, length or "
             "formatNumber");
        return nullptr;
    }
    std::vector<ir::ExprPtr> args;
    args.reserve(expr.operands.size() - 1);
    for (std::size_t i = 1; i < expr.operands.size(); ++i) {
        if (!expr.operands[i]) {
            fail(state, kMalformed, "a call argument is missing", expr.span);
            return nullptr;
        }
        ir::ExprPtr arg = lower_expr(state, *expr.operands[i]);
        if (!arg) {
            return nullptr;
        }
        args.push_back(std::move(arg));
    }
    return ir::make_call(std::string(callee.text), std::move(args));
}

} // namespace tessera::compiler::lowering::internal
