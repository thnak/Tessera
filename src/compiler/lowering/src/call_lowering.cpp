// SPDX-License-Identifier: MIT

// Call lowering: the pure functions of docs/specs/ir-v1.md section 4.2, named without a namespace,
// and the pure methods of ADR-066 item 3 (`filter`, `slice` on a list; the total string methods),
// plus the list sort forms of issue #1625.

#include "expression_lowering_internal.hpp"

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
                                           "parseIntOr", "parseFloatOr"};

// ADR-066 item 3: the total string methods. Each is total (never throws) and locale-independent, so
// it is a pure function of its receiver and arguments like the numeric ones. `slice` is shared with
// the list form: the receiver's type decides which IR kind it lowers to.
// `includes` and `endsWith` (ADR-100) join `startsWith` as the total string predicates.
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

// `list.filter(item => <bool>)` (ADR-066 item 3). The predicate is a single-expression arrow with
// one parameter, because the IR carries the item name and one expression, not a body.
ir::ExprPtr lower_filter(LoweringState& state, const jsx::Expr& call, const jsx::Expr& receiver) {
    if (call.operands.size() != 2 || !call.operands[1] ||
        call.operands[1]->kind != jsx::ExprKind::Arrow) {
        fail(state, kUnsupported,
             "`filter` takes exactly one arrow predicate: `list.filter(item => <bool>)`",
             call.span);
        return nullptr;
    }
    const jsx::Expr& arrow = *call.operands[1];
    if (arrow.params.size() != 1 || arrow.arrow_block_body || arrow.operands.size() != 1 ||
        !arrow.operands[0]) {
        fail(state, kUnsupported,
             "the `filter` predicate is a single expression with one parameter, not a block",
             arrow.span, "write `list.filter(item => item.on)`");
        return nullptr;
    }
    ir::ExprPtr list = lower_expr(state, receiver);
    if (!list) {
        return nullptr;
    }
    // The predicate sees the item name, so it is bound for the predicate's own lowering and shadows
    // any outer name of the same spelling.
    const std::string item = arrow.params.front();
    state.scope.push_back(item);
    ir::ExprPtr predicate = lower_expr(state, *arrow.operands[0]);
    state.scope.pop_back();
    if (!predicate) {
        return nullptr;
    }
    return ir::make_list_filter(std::move(list), item, std::move(predicate));
}

// `list.slice(start[, end])` (ADR-066 item 3). The bounds are int expressions; the IR clamps them,
// so an out-of-range bound is not an error.
ir::ExprPtr lower_list_slice(LoweringState& state, const jsx::Expr& call,
                             const jsx::Expr& receiver) {
    if (call.operands.size() < 2 || call.operands.size() > 3) {
        fail(state, kUnsupported, "`slice` takes one or two bounds: `list.slice(start[, end])`",
             call.span);
        return nullptr;
    }
    ir::ExprPtr list = lower_expr(state, receiver);
    if (!list) {
        return nullptr;
    }
    std::vector<ir::ExprPtr> bounds;
    for (std::size_t i = 1; i < call.operands.size(); ++i) {
        if (!call.operands[i]) {
            fail(state, kMalformed, "a `slice` bound is missing", call.span);
            return nullptr;
        }
        ir::ExprPtr bound = lower_expr(state, *call.operands[i]);
        if (!bound) {
            return nullptr;
        }
        bounds.push_back(std::move(bound));
    }
    return ir::make_list_slice(std::move(list), std::move(bounds));
}

// `list.sort()` / `list.sortBy(item => <key>)` / `list.sort((a, b) => <bool>)` (issue #1625). All
// three forms return a new list: expressions are pure, so the receiver is never mutated (unlike
// JS `Array.prototype.sort`). The comparator is a single-expression arrow like a filter predicate:
// one parameter is a key selector, two are a strict-less predicate.
ir::ExprPtr lower_sort(LoweringState& state, const jsx::Expr& call, const jsx::Expr& receiver,
                       bool key_only) {
    if (call.operands.size() > 2) {
        fail(state, kMalformed, "`sort` takes at most one argument", call.span);
        return nullptr;
    }
    if (call.operands.size() == 2 && !call.operands[1]) {
        fail(state, kMalformed, "a `sort` argument is missing", call.span);
        return nullptr;
    }
    ir::ExprPtr list = lower_expr(state, receiver);
    if (!list) {
        return nullptr;
    }
    if (call.operands.size() == 1) {
        if (key_only) {
            fail(state, kUnsupported, "`sortBy` takes one key arrow: `list.sortBy(item => <key>)`",
                 call.span);
            return nullptr;
        }
        return ir::make_list_sort(std::move(list), "default", "", "", nullptr);
    }
    const jsx::Expr& arrow = *call.operands[1];
    if (arrow.kind != jsx::ExprKind::Arrow || arrow.arrow_block_body ||
        arrow.operands.size() != 1 || !arrow.operands[0]) {
        fail(state, kUnsupported, "the `sort` argument is a single-expression arrow, not a block",
             arrow.span,
             "write `list.sortBy(item => item.name)` or `list.sort((a, b) => a.age < b.age)`");
        return nullptr;
    }
    if (arrow.params.size() == 1) {
        // The binding is a scope for the key expression only, and shadows an outer name.
        const std::string item = arrow.params.front();
        state.scope.push_back(item);
        ir::ExprPtr key = lower_expr(state, *arrow.operands[0]);
        state.scope.pop_back();
        if (!key) {
            return nullptr;
        }
        return ir::make_list_sort(std::move(list), "key", item, "", std::move(key));
    }
    if (arrow.params.size() == 2 && !key_only && arrow.params[0] != arrow.params[1]) {
        const std::string first = arrow.params[0];
        const std::string second = arrow.params[1];
        state.scope.push_back(first);
        state.scope.push_back(second);
        ir::ExprPtr less = lower_expr(state, *arrow.operands[0]);
        state.scope.pop_back();
        state.scope.pop_back();
        if (!less) {
            return nullptr;
        }
        return ir::make_list_sort(std::move(list), "less", first, second, std::move(less));
    }
    fail(state, kUnsupported,
         key_only ? "`sortBy` takes one key arrow: `list.sortBy(item => <key>)`"
                  : "`sort` takes no argument, one key arrow or a two-parameter comparator",
         arrow.span);
    return nullptr;
}

// `list.sortBy(item => key).thenBy(other => key)` (issue #1625). A stable sort applied after
// another is the *more* significant key, so `thenBy` inserts the new key as the inner sort and
// keeps the receiver's key as the outer one: the result orders by (primary, then secondary),
// which is LINQ's ThenBy, with no new IR kind.
ir::ExprPtr lower_then_by(LoweringState& state, const jsx::Expr& call, const jsx::Expr& receiver) {
    if (call.operands.size() != 2 || !call.operands[1] ||
        call.operands[1]->kind != jsx::ExprKind::Arrow) {
        fail(state, kUnsupported, "`thenBy` takes one key arrow: `list.sortBy(f).thenBy(g)`",
             call.span);
        return nullptr;
    }
    const jsx::Expr& arrow = *call.operands[1];
    if (arrow.params.size() != 1 || arrow.arrow_block_body || arrow.operands.size() != 1 ||
        !arrow.operands[0]) {
        fail(state, kUnsupported, "the `thenBy` key is a single expression with one parameter",
             arrow.span, "write `list.sortBy(r => r.age).thenBy(r => r.name)`");
        return nullptr;
    }
    ir::ExprPtr sorted = lower_expr(state, receiver);
    if (!sorted) {
        return nullptr;
    }
    if (sorted->kind != ir::ExprKind::ListSort || sorted->op != "key" ||
        sorted->operands.size() != 2 || !sorted->operands[0] || !sorted->operands[1]) {
        fail(state, kUnsupported, "`thenBy` refines a `sortBy` result", call.span,
             "write `list.sortBy(primary).thenBy(secondary)`");
        return nullptr;
    }
    const std::string item = arrow.params.front();
    state.scope.push_back(item);
    ir::ExprPtr key = lower_expr(state, *arrow.operands[0]);
    state.scope.pop_back();
    if (!key) {
        return nullptr;
    }
    ir::ExprPtr inner =
        ir::make_list_sort(std::move(sorted->operands[0]), "key", item, "", std::move(key));
    return ir::make_list_sort(std::move(inner), "key", sorted->id, "",
                              std::move(sorted->operands[1]));
}

// A pure string method (ADR-066 item 3): `s.trim()`, `s.toUpperCase()`, `s.startsWith(p)`,
// `s.slice(a, b)`, `n.toFixed(d)`. The receiver becomes the first argument of the IR call, so the
// evaluator and codegen see one shape for a function and a method.
ir::ExprPtr lower_string_method(LoweringState& state, const jsx::Expr& call,
                                const jsx::Expr& receiver) {
    const std::string& method = call.operands[0]->text;
    std::vector<ir::ExprPtr> args;
    args.reserve(call.operands.size());
    ir::ExprPtr base = lower_expr(state, receiver);
    if (!base) {
        return nullptr;
    }
    args.push_back(std::move(base));
    for (std::size_t i = 1; i < call.operands.size(); ++i) {
        if (!call.operands[i]) {
            fail(state, kMalformed, "a call argument is missing", call.span);
            return nullptr;
        }
        ir::ExprPtr arg = lower_expr(state, *call.operands[i]);
        if (!arg) {
            return nullptr;
        }
        args.push_back(std::move(arg));
    }
    return ir::make_call(method, std::move(args));
}

// `tesseraMessage("key", epoch[, { name: value }])`: the form the i18n shim pass writes for a
// `t()` call (store-i18n-shims-v1.md section 4). The shim already checked the key and the value
// object, so this only builds the IR `message` (ir-v1-expr.md section 4.6); the epoch operand is
// the `obs::` ref the read depends on (not stored in the IR).
ir::ExprPtr lower_message(LoweringState& state, const jsx::Expr& call) {
    const auto is_values = [](const jsx::ExprPtr& operand) {
        return operand && operand->kind == jsx::ExprKind::Object && !operand->spread_base;
    };
    const auto is_epoch = [](const jsx::ExprPtr& operand) {
        return operand && operand->kind == jsx::ExprKind::Identifier;
    };
    // The values object is the last operand when present. A render read carries the epoch
    // identifier before it; an action read (#1106) has none: `(key)` or `(key, { values })`.
    const std::size_t count = call.operands.size();
    const bool has_key =
        count >= 2 && call.operands[1] && call.operands[1]->kind == jsx::ExprKind::String;
    const bool shaped =
        has_key && (count == 2 ||
                    (count == 3 && (is_epoch(call.operands[2]) || is_values(call.operands[2]))) ||
                    (count == 4 && is_epoch(call.operands[2]) && is_values(call.operands[3])));
    if (!shaped) {
        fail(state, kMalformed,
             "a message needs a literal key, a locale epoch (render reads) and a value object",
             call.span);
        return nullptr;
    }
    // The epoch identifier is the shim's proof that the component reads the locale epoch (the rules
    // saw it as a use of the observable); the IR `message` carries the dependency by kind.
    std::vector<ir::RecordField> arguments;
    const jsx::ExprPtr& values = call.operands.back();
    if (is_values(values)) {
        for (const jsx::ObjectProperty& property : values->properties) {
            if (!property.value) {
                fail(state, kMalformed, "a message value is missing", call.span);
                return nullptr;
            }
            ir::ExprPtr value = lower_expr(state, *property.value);
            if (!value) {
                return nullptr;
            }
            arguments.push_back(ir::RecordField{property.key, std::move(value)});
        }
    }
    return ir::make_message(call.operands[1]->text, std::move(arguments));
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
    // ADR-066 item 3: a method call on a receiver. `filter` and `slice` are the list forms; the
    // total string methods are the rest. Anything else stays rejected.
    if (callee.kind == jsx::ExprKind::Member) {
        if (callee.operands.size() != 1 || !callee.operands[0]) {
            fail(state, kMalformed, "a method call needs a receiver", callee.span);
            return nullptr;
        }
        const jsx::Expr& receiver = *callee.operands[0];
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
        // ADR-111 item 4: `map.get(k)`; `map.has(k)` is the `includes` call below, which codegen
        // turns into a map lookup when the receiver is a map.
        if (callee.text == "get") {
            return lower_map_get(state, expr, receiver);
        }
        if (callee.text == "filter") {
            return lower_filter(state, expr, receiver);
        }
        if (callee.text == "slice") {
            return lower_list_slice(state, expr, receiver);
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
        fail(state, kUnsupported,
             "`." + callee.text +
                 "` is not a pure method; V1 accepts `filter`, `slice`, `trim`, `toUpperCase`, "
                 "`toLowerCase`, `startsWith`, `endsWith`, `includes` and `toFixed` (ir-v1.md "
                 "section 4.2)",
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
    // ADR-111 item 4: `new Set()` is the empty list; `new Set(list)` keeps the first of each
    // equal member. A plain array literal is taken as written.
    if (expr.boolean && callee.text == "Set") {
        if (expr.operands.size() == 1) {
            return ir::make_array({});
        }
        if (!expr.operands[1]) {
            fail(state, kMalformed, "a `new Set` argument is missing", expr.span);
            return nullptr;
        }
        ir::ExprPtr members = lower_expr(state, *expr.operands[1]);
        if (!members || members->kind == ir::ExprKind::Array) {
            return members;
        }
        std::vector<ir::ExprPtr> args;
        args.push_back(std::move(members));
        return ir::make_call("unique", std::move(args));
    }
    if (callee.text == "tesseraMessage") {
        return lower_message(state, expr);
    }
    if (!is_pure_function(callee.text, state.context.frame_functions)) {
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
