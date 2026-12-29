// SPDX-License-Identifier: MIT

// The declared-type walk and text-family inference shared by `value_ops.cpp`'s emission (issue
// #1533: the owning form, which builds a mapped list's `list<elem>` type, and the text-family
// fallback that types a mapped element expression). Split out of `value_ops.cpp` at the 500-line
// hard limit; the emission half stays there.

#include "core/emit_common.hpp"
#include "emit_expr.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"
#include "value_ops.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::internal {

// `local_text_type` is defined in `value_ops.cpp` (declared in `value_ops.hpp`) and read by
// `infer_type` below for a `Ref` in a mapped element or fold position.

namespace {

std::string_view unwrap_optional(std::string_view type) {
    constexpr std::string_view kPrefix = "optional<";
    if (type.size() > kPrefix.size() && type.substr(0, kPrefix.size()) == kPrefix &&
        type.back() == '>') {
        return type.substr(kPrefix.size(), type.size() - kPrefix.size() - 1);
    }
    return type;
}

// Walks `rest` (a dotted member path) from record type `type`; empty when a step is unknown.
std::string_view walk_members(std::span<const ir::RecordType> records, std::string_view type,
                              std::string_view rest) {
    while (!rest.empty() && !type.empty()) {
        const std::size_t next = rest.find('.');
        const std::string_view name = next == std::string_view::npos ? rest : rest.substr(0, next);
        type = record_member_type(records, unwrap_optional(type), name);
        rest = next == std::string_view::npos ? std::string_view{} : rest.substr(next + 1);
    }
    return type;
}

// The declared IR type of a reference or an `a?.b` chain, optional wrappers kept (so a caller
// can tell `optional<string>` from `string`), or empty when it has none. Issue #1533: a mapped
// list's type is built (`list<elem>`), so it is returned by value; a plain ref's view of a
// declared type converts to the same string.
std::string_view expr_ir_type(const ir::Expr& expr, const ir::Component& component,
                              std::span<const ir::RecordType> records,
                              const LocalBindings& locals) {
    if (expr.kind == ir::ExprKind::OptionalField) {
        if (expr.operands.size() != 1 || !expr.operands[0]) {
            return {};
        }
        const std::string_view base = expr_ir_type(*expr.operands[0], component, records, locals);
        return base.empty() ? std::string_view{} : walk_members(records, base, expr.id);
    }
    // Issue #1884: the found index is always an int.
    if (expr.kind == ir::ExprKind::ListFindIndex) {
        return "int";
    }
    // Issue #1610: a filter, slice or sort has its list's type, and `list[i]` the element's (or the
    // member's along its path), so a filter predicate over records and `{rows[i].label}` are typed.
    // Issue #1533: a map/reduce is handled by the owning walk below; this view walk keeps the
    // filter/slice/sort/index cases, whose types are substrings of a declared type.
    if ((expr.kind == ir::ExprKind::ListFilter || expr.kind == ir::ExprKind::ListSlice ||
         expr.kind == ir::ExprKind::ListSort || expr.kind == ir::ExprKind::ListConcat ||
         expr.kind == ir::ExprKind::ListIndex) &&
        !expr.operands.empty() && expr.operands[0]) {
        const std::string_view list = expr_ir_type(*expr.operands[0], component, records, locals);
        if (expr.kind != ir::ExprKind::ListIndex) {
            return list;
        }
        constexpr std::string_view kList = "list<";
        if (list.size() <= kList.size() + 1 || list.substr(0, kList.size()) != kList) {
            return {};
        }
        const std::string_view element = list.substr(kList.size(), list.size() - kList.size() - 1);
        return expr.id.empty() ? element : walk_members(records, element, expr.id);
    }
    if (expr.kind == ir::ExprKind::Literal) {
        if (std::holds_alternative<bool>(expr.literal)) {
            return "bool";
        }
        if (std::holds_alternative<std::int64_t>(expr.literal)) {
            return "int";
        }
        if (std::holds_alternative<double>(expr.literal)) {
            return "double";
        }
        if (std::holds_alternative<std::string>(expr.literal)) {
            return "string";
        }
        return {};
    }
    // Issue #1884: `Math.max(...list)` / `Math.min(...list)` have the list's element type.
    if (expr.kind == ir::ExprKind::Call && expr.id == "regexTest") {
        return "bool";
    }
    if (expr.kind == ir::ExprKind::Call && expr.id == "hsvToHex") {
        return "string";
    }
    if (expr.kind == ir::ExprKind::Call && expr.id == "hexToHsv") {
        return "double";
    }
    // Issue #1533: a map's keys are strings, and `new Set(list)` has its list's type.
    if (expr.kind == ir::ExprKind::Call && expr.id == "mapKeys") {
        return "list<string>";
    }
    // Issue #1533: `m[k]` has the map's value type, so it prints in a template or a text child.
    if (expr.kind == ir::ExprKind::Call && expr.id == "mapGet" && expr.operands.size() == 2 &&
        expr.operands[0]) {
        const std::string_view map = expr_ir_type(*expr.operands[0], component, records, locals);
        constexpr std::string_view kMap = "map<string,";
        if (map.size() > kMap.size() + 1 && map.substr(0, kMap.size()) == kMap &&
            map.back() == '>') {
            return map.substr(kMap.size(), map.size() - kMap.size() - 1);
        }
        return {};
    }
    if (expr.kind == ir::ExprKind::Call && expr.id == "unique" && expr.operands.size() == 1 &&
        expr.operands[0]) {
        return expr_ir_type(*expr.operands[0], component, records, locals);
    }
    if (expr.kind == ir::ExprKind::Call && (expr.id == "maxOf" || expr.id == "minOf") &&
        expr.operands.size() == 1 && expr.operands[0]) {
        const std::string_view list = expr_ir_type(*expr.operands[0], component, records, locals);
        constexpr std::string_view kList = "list<";
        if (list.size() > kList.size() + 1 && list.substr(0, kList.size()) == kList) {
            return list.substr(kList.size(), list.size() - kList.size() - 1);
        }
        return {};
    }
    if (expr.kind != ir::ExprKind::Ref) {
        return {};
    }
    // A read a condition proves present has the inner type.
    const auto narrowed = [&expr](std::string_view type) {
        return leaf_present(expr) ? unwrap_optional(type) : type;
    };
    const std::string_view id = expr.id;
    if (const LocalBinding* local = find_local(locals, id)) {
        return narrowed(local->ir_type);
    }
    const std::size_t dot = id.find('.');
    if (dot != std::string_view::npos) {
        if (const LocalBinding* local = find_local(locals, id.substr(0, dot))) {
            return narrowed(walk_members(records, local->ir_type, id.substr(dot + 1)));
        }
    }
    if (const std::string_view type = declared_ir_type(component, id); !type.empty()) {
        return narrowed(type);
    }
    for (std::size_t cut = id.rfind('.'); cut != std::string_view::npos;
         cut = cut == 0 ? std::string_view::npos : id.rfind('.', cut - 1)) {
        if (const std::string_view base = declared_ir_type(component, id.substr(0, cut));
            !base.empty()) {
            return narrowed(walk_members(records, base, id.substr(cut + 1)));
        }
    }
    return {};
}

} // namespace

// The IR type name of an inferred text family's value; defined after `infer_type` below, which
// it reads (declared here because the owning walk below it reads it).
std::string inferred_text_type_name(const ir::Expr& expr, const ir::Component& component,
                                    std::span<const ir::RecordType> records,
                                    const LocalBindings& locals);

// The owning form of `expr_ir_type`: a mapped list's type (`list<elem>`) is built, so only an
// owning result can carry it. Issue #1533: a map's element type is its element expression's, and
// a reduce's is its fold expression's (the accumulator's), so `rows.map(r => r.id).reduce(...)`
// and a reduce whose accumulator reads a member stay typed through the chain. Every other kind
// delegates to the view walk, with one exception: a mapped element or fold expression that is a
// binary/unary/conditional/call has no declared type of its own, so its text family (the same
// inference `infer_type` uses for a text position) names the element type — `i + r.id` is an int
// element, and a reduce over it folds ints, not strings.
std::string expr_ir_type_owned(const ir::Expr& expr, const ir::Component& component,
                               std::span<const ir::RecordType> records,
                               const LocalBindings& locals) {
    // Issue #1533: a list-preserving source (a derivation, a spread, a Set), `Object.keys` and
    // `Object.values` keep or name a list type an owning result can carry.
    if (expr.kind == ir::ExprKind::Call && (expr.id == "mapKeys" || expr.id == "mapValues") &&
        !expr.operands.empty() && expr.operands[0]) {
        if (expr.id == "mapKeys") {
            return "list<string>";
        }
        const std::string_view map = expr_ir_type(*expr.operands[0], component, records, locals);
        constexpr std::string_view kMap = "map<string,";
        if (map.size() > kMap.size() + 1 && map.substr(0, kMap.size()) == kMap &&
            map.back() == '>') {
            return "list<" + std::string(map.substr(kMap.size(), map.size() - kMap.size() - 1)) +
                   ">";
        }
        return {};
    }
    if (expr.kind == ir::ExprKind::Call && expr.id == "unique" && !expr.operands.empty() &&
        expr.operands[0]) {
        return expr_ir_type_owned(*expr.operands[0], component, records, locals);
    }
    if ((expr.kind == ir::ExprKind::ListFilter || expr.kind == ir::ExprKind::ListSlice ||
         expr.kind == ir::ExprKind::ListSort || expr.kind == ir::ExprKind::ListConcat) &&
        !expr.operands.empty() && expr.operands[0]) {
        return expr_ir_type_owned(*expr.operands[0], component, records, locals);
    }
    if (expr.kind != ir::ExprKind::ListMap && expr.kind != ir::ExprKind::ListReduce) {
        std::string declared = std::string(expr_ir_type(expr, component, records, locals));
        if (declared.empty()) {
            declared = inferred_text_type_name(expr, component, records, locals);
        }
        return declared;
    }
    const std::size_t value_index = expr.kind == ir::ExprKind::ListMap ? 1 : 2;
    if (expr.operands.size() <= value_index || !expr.operands[value_index]) {
        return {};
    }
    LocalBindings inner = locals;
    const std::string list_type = expr_ir_type_owned(*expr.operands[0], component, records, locals);
    constexpr std::string_view kList = "list<";
    std::string element_type = "string";
    if (list_type.size() > kList.size() + 1 && list_type.substr(0, kList.size()) == kList) {
        element_type = list_type.substr(kList.size(), list_type.size() - kList.size() - 1);
    }
    if (expr.kind == ir::ExprKind::ListReduce) {
        std::string acc_type;
        if (expr.operands.size() > 1 && expr.operands[1]) {
            acc_type = expr_ir_type_owned(*expr.operands[1], component, records, locals);
        }
        inner.push_back(LocalBinding{expr.id, expr.id, acc_type.empty() ? "string" : acc_type});
        inner.push_back(LocalBinding{expr.id2, expr.id2, element_type});
    } else {
        inner.push_back(LocalBinding{expr.id, expr.id, element_type});
        if (!expr.id2.empty()) {
            inner.push_back(LocalBinding{expr.id2, expr.id2, "int"});
        }
    }
    const std::string value =
        expr_ir_type_owned(*expr.operands[value_index], component, records, inner);
    if (expr.kind == ir::ExprKind::ListReduce) {
        if (!value.empty()) {
            return value;
        }
        return expr.operands.size() > 1 && expr.operands[1]
                   ? expr_ir_type_owned(*expr.operands[1], component, records, locals)
                   : std::string();
    }
    return value.empty() ? std::string() : "list<" + value + ">";
}

std::optional<TextValueType> infer_type(const ir::Expr& expr, const ir::Component& component,
                                        std::span<const ir::RecordType> records,
                                        const LocalBindings& locals) {
    switch (expr.kind) {
    case ir::ExprKind::Literal:
        if (std::holds_alternative<bool>(expr.literal)) {
            return TextValueType::Bool;
        }
        if (std::holds_alternative<std::int64_t>(expr.literal)) {
            return TextValueType::Int;
        }
        if (std::holds_alternative<double>(expr.literal)) {
            return TextValueType::Float;
        }
        if (std::holds_alternative<std::string>(expr.literal)) {
            return TextValueType::String;
        }
        return std::nullopt;
    case ir::ExprKind::Ref:
        if (leaf_present(expr)) {
            const std::string_view type = expr_ir_type(expr, component, records, locals);
            if (!type.empty()) {
                return text_value_type(type);
            }
        }
        if (const std::optional<TextValueType> local = local_text_type(locals, expr.id, records)) {
            return local;
        }
        return declared_text_type(component, records, expr.id);
    case ir::ExprKind::Template:
        return TextValueType::String;
    case ir::ExprKind::Binary: {
        static constexpr std::string_view kBoolOps[] = {
            "==", "!=", "<", "<=", ">", ">=", "&&", "||"};
        for (const std::string_view op : kBoolOps) {
            if (expr.op == op) {
                return TextValueType::Bool;
            }
        }
        if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
            return std::nullopt;
        }
        const std::optional<TextValueType> left =
            infer_type(*expr.operands[0], component, records, locals);
        const std::optional<TextValueType> right =
            infer_type(*expr.operands[1], component, records, locals);
        // `+` with a string on either side is concatenation and yields a string (ir-v1-expr.md
        // section 4.1, issue #1250); the emitted C++ concatenates then. Every other operator stays
        // numeric, with a string operand rejected.
        if (expr.op == "+" && (left == TextValueType::String || right == TextValueType::String)) {
            return TextValueType::String;
        }
        if (!left || !right || *left == TextValueType::String || *right == TextValueType::String ||
            *left == TextValueType::Bool || *right == TextValueType::Bool) {
            return std::nullopt;
        }
        if (expr.op == "/" || *left == TextValueType::Float || *right == TextValueType::Float) {
            return TextValueType::Float;
        }
        return TextValueType::Int;
    }
    case ir::ExprKind::Unary:
        if (expr.op == "!") {
            return TextValueType::Bool;
        }
        if (expr.operands.size() != 1 || !expr.operands[0]) {
            return std::nullopt;
        }
        return infer_type(*expr.operands[0], component, records, locals);
    case ir::ExprKind::Conditional: {
        if (expr.operands.size() != 3 || !expr.operands[1] || !expr.operands[2]) {
            return std::nullopt;
        }
        const std::optional<TextValueType> then_type =
            infer_type(*expr.operands[1], component, records, locals);
        const std::optional<TextValueType> else_type =
            infer_type(*expr.operands[2], component, records, locals);
        if (!then_type || !else_type || *then_type != *else_type) {
            return std::nullopt;
        }
        return then_type;
    }
    case ir::ExprKind::Call:
        if (expr.id == "toInt") {
            return TextValueType::Int;
        }
        // Issue #1887 slice 5a: a numeric conversion has the type it names.
        if (const std::optional<ir::NumericType> target = ir::find_numeric_type(expr.id)) {
            return ir::is_integral(*target) ? TextValueType::Int : TextValueType::Float;
        }
        if (expr.id == "toFloat" || expr.id == "floor" || expr.id == "ceil" || expr.id == "round") {
            return TextValueType::Float;
        }
        if (expr.id == "length") {
            // `length` is `int` in both forms (ir-v1-expr.md section 4.2): code points of a string,
            // elements of a list. Typing it as a string made `{`${length(x)}`` a text position that
            // then printed through the string overload, and made `length(x) === 0` reject.
            return TextValueType::Int;
        }
        if (expr.id == "formatNumber" || expr.id == "hsvToHex" || expr.id == "qrPath") {
            return TextValueType::String;
        }
        if (expr.id == "hexToHsv") {
            return TextValueType::Float;
        }
        if (expr.id == "regexTest") {
            return TextValueType::Bool;
        }
        if (expr.id == "mapGet") {
            const std::string_view value = expr_ir_type(expr, component, records, locals);
            return value.empty() ? std::nullopt : text_value_type(value);
        }
        if (expr.id == "maxOf" || expr.id == "minOf") {
            // Issue #1884: the extremum of a list is its element type (for text interpolation).
            if (expr.operands.size() != 1 || !expr.operands[0]) {
                return std::nullopt;
            }
            const std::string_view element = expr_ir_type(expr, component, records, locals);
            return element.empty() ? std::nullopt : text_value_type(element);
        }
        if (expr.operands.empty() || !expr.operands[0]) {
            return std::nullopt;
        }
        return infer_type(*expr.operands[0], component, records, locals);
    case ir::ExprKind::HandlerRef:
        return std::nullopt;
    case ir::ExprKind::Array:
        // A list literal has no printable text form (a list is not interpolated in v1).
        return std::nullopt;
    case ir::ExprKind::Record:
        // A record value has no printable text form either (section 4.3: a value position only).
        return std::nullopt;
    case ir::ExprKind::OptionalField:
        // ADR-066 item 1 (#1139): printable as the field's type; an absent base prints as the
        // type's zero value (emit_value_ops wraps it in `value_or`).
        return text_value_type(unwrap_optional(expr_ir_type(expr, component, records, locals)));
    case ir::ExprKind::Coalesce:
        // `a ?? b` is the fallback's type: the value side is an optional of it.
        if (expr.operands.size() != 2 || !expr.operands[1]) {
            return std::nullopt;
        }
        return infer_type(*expr.operands[1], component, records, locals);
    case ir::ExprKind::ListFilter:
    case ir::ExprKind::ListSlice:
    case ir::ExprKind::ListConcat:
    case ir::ExprKind::ListSort:
    case ir::ExprKind::ListMap:
        // ADR-066 item 3 / issue #1533: a list operation yields a list, which is not interpolated
        // in v1.
        return std::nullopt;
    case ir::ExprKind::ListFindIndex:
        // Issue #1884: the found index is an int, printable as text.
        return TextValueType::Int;
    case ir::ExprKind::ListReduce: {
        // Issue #1533: a fold yields its accumulator's type, so `{rows.reduce((a, r) => a + r.n,
        // 0)}` is a printable text position exactly as the evaluator's int fold is.
        if (const std::string type = expr_ir_type_owned(expr, component, records, locals);
            !type.empty()) {
            return text_value_type(type);
        }
        if (expr.operands.size() != 3 || !expr.operands[1]) {
            return std::nullopt;
        }
        return infer_type(*expr.operands[1], component, records, locals);
    }
    case ir::ExprKind::ListIndex: {
        // Issue #1610: the element's (or member's) declared type; else the fallback's, which is the
        // zero value of the result type or the `?? d` the source wrote.
        if (const std::string_view type = expr_ir_type(expr, component, records, locals);
            !type.empty()) {
            return text_value_type(type);
        }
        if (expr.operands.size() != 3 || !expr.operands[2]) {
            return std::nullopt;
        }
        return infer_type(*expr.operands[2], component, records, locals);
    }
    case ir::ExprKind::RecordUpdate:
        // A record update yields a record, which has no printable text form either.
        return std::nullopt;
    case ir::ExprKind::Message:
        // A catalog message is a string (issue #1046).
        return TextValueType::String;
    case ir::ExprKind::TypeGuard:
        // ADR-140 section 2 (#1796): a type guard predicate is a bool.
        return TextValueType::Bool;
    case ir::ExprKind::CheckCast:
        // A checked cast keeps the value's type, which this inference does not track for a dynamic
        // target; text positions stay untyped rather than guessing.
        return std::nullopt;
    case ir::ExprKind::Lambda:
    case ir::ExprKind::Invoke:
    case ir::ExprKind::ComponentRef:
    case ir::ExprKind::Element:
        // ADR-140 section 3.1/3.2 (#1797): interpreted-tier dynamic expressions; codegen rejects
        // them before reaching type inference.
        return std::nullopt;
    }
    return std::nullopt;
}

// The IR type name of an inferred text family's value, or empty: the mapped-element fallback in
// `expr_ir_type_owned` (issue #1533). Defined after `infer_type`, which it reads.
std::string inferred_text_type_name(const ir::Expr& expr, const ir::Component& component,
                                    std::span<const ir::RecordType> records,
                                    const LocalBindings& locals) {
    const std::optional<TextValueType> family = infer_type(expr, component, records, locals);
    if (!family) {
        return {};
    }
    switch (*family) {
    case TextValueType::Bool:
        return "bool";
    case TextValueType::Int:
        return "int";
    case TextValueType::Float:
        return "double";
    case TextValueType::String:
        return "string";
    }
    return {};
}

std::string expr_ir_type_string(const ir::Expr& expr, const ir::Component& component,
                                std::span<const ir::RecordType> records,
                                const LocalBindings& locals) {
    return expr_ir_type_owned(expr, component, records, locals);
}

std::optional<TextValueType> infer_text_type(const ir::Expr& expr, const ir::Component& component,
                                             std::span<const ir::RecordType> records,
                                             const LocalBindings& locals) {
    return infer_type(expr, component, records, locals);
}

} // namespace tessera::compiler::codegen::internal
