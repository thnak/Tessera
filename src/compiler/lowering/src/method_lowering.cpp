// SPDX-License-Identifier: MIT

// The receiver-taking pure methods of ADR-066 item 3 (`filter`, the list and string forms of
// `slice`, the issue #1625 sort forms, the total string methods) and the `tesseraMessage` form
// (store-i18n-shims-v1.md section 4), split out of call_lowering.cpp at the 500-line limit; the
// bare-function dispatch there calls in. Everything here is a pure function of its receiver, so
// the evaluator and codegen see one shape for a function and a method.

#include "expression_lowering_internal.hpp"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {

constexpr std::string_view kUnsupported = "TESSERA_IR_UNSUPPORTED";
constexpr std::string_view kMalformed = "TESSERA_IR_MALFORMED";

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

// Whether an arrow body is a JSX element (the render-loop `.map` body). Issue #1533: a `.map`
// whose body is an element is the render path, never the value form; any other single expression
// is a value body. The parser's `check_call_rules` makes the same cut for the render loop's key
// rule, so the two agree on where the cut falls.
bool is_jsx_element_body(const jsx::Expr& arrow) {
    return !arrow.arrow_block_body && arrow.operands.size() == 1 && arrow.operands[0] &&
           arrow.operands[0]->kind == jsx::ExprKind::Jsx && arrow.operands[0]->jsx != nullptr &&
           arrow.operands[0]->jsx->kind == jsx::JsxKind::Element;
}

// `list.map(item => <value>)` in a value position (issue #1533). One or two parameters (item,
// optional index) and a single-expression pure body, exactly like a filter predicate. A JSX
// element body is the render loop and reaches here only by mistake: the call dispatcher routes a
// value-position map here, and an element body is rejected by name rather than lowered as a loop.
ir::ExprPtr lower_map(LoweringState& state, const jsx::Expr& call, const jsx::Expr& receiver) {
    if (call.operands.size() != 2 || !call.operands[1] ||
        call.operands[1]->kind != jsx::ExprKind::Arrow) {
        fail(state, kUnsupported,
             "`map` takes exactly one arrow: `list.map(item => <value>)` in a value position, or "
             "`list.map(item => (<Row key={item.id} />))` in render position",
             call.span);
        return nullptr;
    }
    const jsx::Expr& arrow = *call.operands[1];
    if (arrow.params.empty() || arrow.params.size() > 2 || arrow.arrow_block_body ||
        arrow.operands.size() != 1 || !arrow.operands[0]) {
        fail(state, kUnsupported,
             "the `map` arrow is a single expression with one parameter (item) or two (item, "
             "index), not a block",
             arrow.span,
             "write `list.map(item => item.id)` or"
             " `list.map((item, index) => index)`");
        return nullptr;
    }
    if (is_jsx_element_body(arrow)) {
        fail(state, kUnsupported,
             "a `.map` that returns a JSX element is a render loop, not a value; write it in "
             "render position",
             arrow.span);
        return nullptr;
    }
    if (arrow.params.size() == 2 && arrow.params[0] == arrow.params[1]) {
        fail(state, kUnsupported, "the `map` item and index are distinct names", arrow.span);
        return nullptr;
    }
    ir::ExprPtr list = lower_expr(state, receiver);
    if (!list) {
        return nullptr;
    }
    // The element expression sees the item (and index) names, so they are bound for its lowering
    // and shadow any outer name of the same spelling, exactly as a filter predicate's item.
    const std::string item = arrow.params.front();
    const std::string index = arrow.params.size() == 2 ? arrow.params[1] : std::string();
    state.scope.push_back(item);
    if (!index.empty()) {
        state.scope.push_back(index);
    }
    ir::ExprPtr value = lower_expr(state, *arrow.operands[0]);
    if (!index.empty()) {
        state.scope.pop_back();
    }
    state.scope.pop_back();
    if (!value) {
        return nullptr;
    }
    return ir::make_list_map(std::move(list), item, index, std::move(value));
}

// `list.reduce((acc, item) => <value>, init)` (issue #1533). Two parameters (accumulator, item)
// and a single-expression pure body, plus the required initial value. The IR carries two binding
// fields, so a third (index) parameter is rejected by name; the initial argument is required (no
// JS no-init overload), so an empty list yields it.
ir::ExprPtr lower_reduce(LoweringState& state, const jsx::Expr& call, const jsx::Expr& receiver) {
    if (call.operands.size() != 3 || !call.operands[1] || !call.operands[2] ||
        call.operands[1]->kind != jsx::ExprKind::Arrow) {
        fail(state, kUnsupported,
             "`reduce` takes an arrow and an initial value: "
             "`list.reduce((acc, item) => <value>, init)`",
             call.span);
        return nullptr;
    }
    const jsx::Expr& arrow = *call.operands[1];
    if (arrow.params.size() != 2 || arrow.arrow_block_body || arrow.operands.size() != 1 ||
        !arrow.operands[0]) {
        fail(state, kUnsupported,
             "the `reduce` arrow is a single expression with two parameters (accumulator, item), "
             "not a block",
             arrow.span, "write `list.reduce((sum, x) => sum + x, 0)`");
        return nullptr;
    }
    if (arrow.params[0] == arrow.params[1]) {
        fail(state, kUnsupported, "the `reduce` accumulator and item are distinct names",
             arrow.span);
        return nullptr;
    }
    ir::ExprPtr list = lower_expr(state, receiver);
    if (!list) {
        return nullptr;
    }
    ir::ExprPtr initial = lower_expr(state, *call.operands[2]);
    if (!initial) {
        return nullptr;
    }
    // The fold expression sees the accumulator and item names, bound for its lowering only.
    const std::string acc = arrow.params.front();
    const std::string item = arrow.params[1];
    state.scope.push_back(acc);
    state.scope.push_back(item);
    ir::ExprPtr value = lower_expr(state, *arrow.operands[0]);
    state.scope.pop_back();
    state.scope.pop_back();
    if (!value) {
        return nullptr;
    }
    return ir::make_list_reduce(std::move(list), acc, item, std::move(initial), std::move(value));
}

// `list.findIndex(item => <bool>)` (issue #1884): the predicate is one pure single-expression
// arrow with one parameter (item) or two (item, index), like `.map`; the result is the first
// matching zero-based index as an `int`, or -1. The index binding is the element's position.
ir::ExprPtr lower_find_index(LoweringState& state, const jsx::Expr& call,
                             const jsx::Expr& receiver) {
    if (call.operands.size() != 2 || !call.operands[1] ||
        call.operands[1]->kind != jsx::ExprKind::Arrow) {
        fail(state, kUnsupported,
             "`findIndex` takes exactly one arrow predicate: `list.findIndex(item => <bool>)`",
             call.span);
        return nullptr;
    }
    const jsx::Expr& arrow = *call.operands[1];
    if (arrow.params.empty() || arrow.params.size() > 2 || arrow.arrow_block_body ||
        arrow.operands.size() != 1 || !arrow.operands[0]) {
        fail(state, kUnsupported,
             "the `findIndex` arrow is a single expression with one parameter (item) or two "
             "(item, index), not a block",
             arrow.span, "write `list.findIndex(item => item.id === id)`");
        return nullptr;
    }
    if (arrow.params.size() == 2 && arrow.params[0] == arrow.params[1]) {
        fail(state, kUnsupported, "the `findIndex` item and index are distinct names", arrow.span);
        return nullptr;
    }
    ir::ExprPtr list = lower_expr(state, receiver);
    if (!list) {
        return nullptr;
    }
    const std::string item = arrow.params.front();
    const std::string index = arrow.params.size() == 2 ? arrow.params[1] : std::string();
    state.scope.push_back(item);
    if (!index.empty()) {
        state.scope.push_back(index);
    }
    ir::ExprPtr predicate = lower_expr(state, *arrow.operands[0]);
    if (!index.empty()) {
        state.scope.pop_back();
    }
    state.scope.pop_back();
    if (!predicate) {
        return nullptr;
    }
    return ir::make_list_find_index(std::move(list), item, index, std::move(predicate));
}

// The bounds of a `slice` call: one or two int expressions, in source order, over an
// already-lowered receiver. Both forms share it (the list form and the string form clamp
// identically); a missing operand is malformed, a free bound is not an error. Null when a bound
// failed (the error is already recorded).
std::optional<std::vector<ir::ExprPtr>> lower_slice_bounds(LoweringState& state,
                                                           const jsx::Expr& call) {
    std::vector<ir::ExprPtr> bounds;
    for (std::size_t i = 1; i < call.operands.size(); ++i) {
        if (!call.operands[i]) {
            fail(state, kMalformed, "a `slice` bound is missing", call.span);
            return std::nullopt;
        }
        ir::ExprPtr bound = lower_expr(state, *call.operands[i]);
        if (!bound) {
            return std::nullopt;
        }
        bounds.push_back(std::move(bound));
    }
    return bounds;
}

ir::ExprPtr lower_list_slice_from(LoweringState& state, const jsx::Expr& call, ir::ExprPtr list);

// `list.slice(start[, end])` (ADR-066 item 3). The bounds are int expressions; the IR clamps them,
// so an out-of-range bound is not an error.
ir::ExprPtr lower_list_slice(LoweringState& state, const jsx::Expr& call,
                             const jsx::Expr& receiver) {
    if (call.operands.size() < 2 || call.operands.size() > 3) {
        fail(state, kUnsupported, "`slice` takes one or two bounds: `list.slice(start[, end])`",
             call.span);
        return nullptr;
    }
    return lower_list_slice_from(state, call, lower_expr(state, receiver));
}

// `list.slice(start[, end])` over a receiver the caller already lowered (for the declared-type
// read in the dispatch below), so the receiver lowers exactly once.
ir::ExprPtr lower_list_slice_from(LoweringState& state, const jsx::Expr& call, ir::ExprPtr list) {
    if (!list) {
        return nullptr;
    }
    std::optional<std::vector<ir::ExprPtr>> bounds = lower_slice_bounds(state, call);
    if (!bounds) {
        return nullptr;
    }
    return ir::make_list_slice(std::move(list), std::move(*bounds));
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

// `s.slice(start[, end])` over a receiver the dispatch already lowered and typed as a string
// (issue #1610's `static_type`), so the receiver lowers exactly once and the bounds share the
// list form's helper. The string form is total like the other string methods: one or two bounds
// or `lower_list_slice`'s arity diagnostic, kept identical for both forms.
ir::ExprPtr lower_string_slice_from(LoweringState& state, const jsx::Expr& call, ir::ExprPtr base) {
    if (call.operands.size() < 2 || call.operands.size() > 3) {
        fail(state, kUnsupported, "`slice` takes one or two bounds: `list.slice(start[, end])`",
             call.span);
        return nullptr;
    }
    if (!base) {
        return nullptr;
    }
    std::optional<std::vector<ir::ExprPtr>> bounds = lower_slice_bounds(state, call);
    if (!bounds) {
        return nullptr;
    }
    std::vector<ir::ExprPtr> args;
    args.reserve(bounds->size() + 1);
    args.push_back(std::move(base));
    for (ir::ExprPtr& bound : *bounds) {
        args.push_back(std::move(bound));
    }
    return ir::make_call("slice", std::move(args));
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

} // namespace tessera::compiler::lowering::internal
