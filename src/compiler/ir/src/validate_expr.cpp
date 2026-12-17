// SPDX-License-Identifier: MIT

// Expression, action, type and span checks (docs/specs/ir-v1.md sections 4, 8 and 9).

#include "validate_internal.hpp"
#include "validate_record_detail.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string_view>
#include <utility>

namespace tessera::compiler::ir {
namespace {

constexpr std::string_view kBinaryOps[] = {
    "+", "-", "*", "/", "%", "==", "!=", "<", "<=", ">", ">=", "&&", "||"};
constexpr std::string_view kUnaryOps[] = {"!", "-", "+"};
// ir-v1.md section 4.2. The string methods (ADR-066 item 3, plus `endsWith`/`includes` of ADR-100)
// each take their receiver as the first argument, so a method call and a function call are one
// shape.
constexpr std::string_view kFunctions[] = {
    "min", "max", "clamp", "abs", "floor", "ceil", "round", "toInt", "toFloat", "length",
    "formatNumber", "compare", "trim", "toUpperCase", "toLowerCase", "startsWith", "slice",
    "toFixed", "parseIntOr", "parseFloatOr", "endsWith", "includes", "unique",
    // ADR-111 item 4: the `map<string,V>` operations (ir-v1-expr.md section 4.2).
    "mapOf", "mapGet", "mapHas", "mapSet", "mapDelete", "mapKeys"};
// `element` is a named slot and `list<element>` an indexed one (ADR-131).
constexpr std::string_view kPrimitiveTypes[] = {"bool",   "int",      "float",    "string", "color",
                                                "length", "node_ref", "children", "element"};

template<std::size_t N> bool contains(const std::string_view (&list)[N], std::string_view value) {
    return std::find(std::begin(list), std::end(list), value) != std::end(list);
}

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

bool is_local(const LocalNames& locals, std::string_view name) {
    return std::find(locals.begin(), locals.end(), name) != locals.end();
}

bool valid_type(std::string_view type) {
    if (type.empty()) {
        return false;
    }
    if (contains(kPrimitiveTypes, type) || is_numeric_type(type) ||
        !scalar_callback_payload(type).empty()) {
        return true;
    }
    for (const std::string_view wrapper : {"list<", "optional<"}) {
        if (starts_with(type, wrapper) && type.back() == '>') {
            return valid_type(type.substr(wrapper.size(), type.size() - wrapper.size() - 1));
        }
    }
    // `map<string,V>` (ADR-111 item 4): string keys only, any value type but another map.
    constexpr std::string_view kMapPrefix = "map<string,";
    if (starts_with(type, kMapPrefix) && type.back() == '>') {
        return valid_type(type.substr(kMapPrefix.size(), type.size() - kMapPrefix.size() - 1));
    }
    // An identifier: a declared record or a payload record name. Which one is section 2.2's type
    // table check (`validate_type_names`), not a shape rule.
    const auto word = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == '_';
    };
    return !(type.front() >= '0' && type.front() <= '9') &&
           std::all_of(type.begin(), type.end(), word);
}

} // namespace

// A reference id is a scoped id (`state::x`), a prop (`prop::x`) or a local name, each optionally
// followed by `.field` for a record field.
bool reference_resolves(const ComponentScope& scope, const LocalNames& locals,
                        std::string_view id) {
    const std::string base(id.substr(0, id.find('.')));
    if (starts_with(base, "prop::")) {
        return scope.props.count(base.substr(6)) != 0;
    }
    if (starts_with(base, "state::") || starts_with(base, "ref::") || starts_with(base, "anim::") ||
        starts_with(base, "env::") || starts_with(base, "beh::") || starts_with(base, "res::") ||
        starts_with(base, "obs::")) {
        return scope.ids.count(base) != 0;
    }
    return is_local(locals, base);
}

void ValidationContext::report(std::string code, std::string message, const SourceSpan& span) {
    diagnostics.push_back(IrDiagnostic{std::move(code), std::move(message), span});
}

void require_expr(ValidationContext& context, const ComponentScope& scope, const LocalNames& locals,
                  const Expr* expr, const SourceSpan& where, const std::string& what,
                  bool record_value_allowed) {
    if (expr == nullptr) {
        context.report("TESSERA_IR_MALFORMED", what + " is missing", where);
        return;
    }
    validate_expr(context, scope, locals, expr, where, record_value_allowed);
}

void validate_expr(ValidationContext& context, const ComponentScope& scope,
                   const LocalNames& locals, const Expr* expr, const SourceSpan& where,
                   bool record_value_allowed) {
    if (expr == nullptr) {
        return;
    }
    const auto operands = [&](std::size_t count, const char* what) {
        if (expr->operands.size() != count) {
            context.report("TESSERA_IR_MALFORMED",
                           std::string(what) + " needs " + std::to_string(count) + " operand(s)",
                           where);
        }
        for (const auto& operand : expr->operands) {
            require_expr(context, scope, locals, operand.get(), where, "an operand");
        }
    };
    switch (expr->kind) {
    case ExprKind::Literal:
        if (const auto* number = std::get_if<double>(&expr->literal);
            number != nullptr && !std::isfinite(*number)) {
            context.report("TESSERA_IR_LITERAL", "a float literal must be finite", where);
        }
        break;
    case ExprKind::Ref:
        if (starts_with(expr->id, "stage::")) {
            // ADR-126: the Stage clock, readable only in the props of a Stage3D node.
            const bool field = expr->id == "stage::clock.elapsed" ||
                               expr->id == "stage::clock.delta" || expr->id == "stage::clock.frame";
            if (!context.stage_props) {
                context.report("TESSERA_IR_STAGE_CLOCK",
                               "`" + expr->id + "` is only readable in the props of a Stage3D node",
                               where);
            } else if (!field) {
                context.report("TESSERA_IR_STAGE_CLOCK",
                               "unknown Stage clock field `" + expr->id +
                                   "`; the clock has elapsed, delta and frame",
                               where);
            }
            break;
        }
        if (!reference_resolves(scope, locals, expr->id)) {
            context.report("TESSERA_IR_UNRESOLVED", "unresolved reference `" + expr->id + "`",
                           where);
        } else {
            // Section 4.3: a dotted ref into a declared record must name a member it has.
            validate_reference_member(context, scope, expr->id, where);
        }
        break;
    case ExprKind::Binary:
        if (!contains(kBinaryOps, expr->op)) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "unsupported binary operator `" + expr->op + "`", where);
        }
        operands(2, "a binary expression");
        break;
    case ExprKind::Unary:
        if (!contains(kUnaryOps, expr->op)) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "unsupported unary operator `" + expr->op + "`", where);
        }
        operands(1, "a unary expression");
        break;
    case ExprKind::Conditional:
        operands(3, "a conditional");
        break;
    case ExprKind::Template:
        for (const auto& part : expr->parts) {
            if (part.expr) {
                validate_expr(context, scope, locals, part.expr.get(), where);
            }
        }
        break;
    case ExprKind::Call:
        if (!contains(kFunctions, expr->id) && !is_numeric_type(expr->id) &&
            !(context.stage_props && is_frame_function(expr->id))) {
            context.report("TESSERA_IR_UNSUPPORTED", "unsupported function `" + expr->id + "`",
                           where);
        }
        // #1887 slice 5a: `int32_t(x)` and the other numeric type names are the explicit
        // conversions. Exactly one operand, and an operand that can never be a number (a string,
        // a boolean, a list or a record) is rejected here; a typed operand (a ref, a call) is
        // checked by the evaluator and by the C++ compiler, as for every other numeric function.
        if (is_numeric_type(expr->id)) {
            if (expr->operands.size() != 1) {
                context.report("TESSERA_IR_MALFORMED",
                               "the conversion `" + expr->id + "` needs 1 operand(s)", where);
            } else if (const Expr* operand = expr->operands[0].get(); operand != nullptr) {
                const bool non_numeric_literal =
                    operand->kind == ExprKind::Literal &&
                    (std::holds_alternative<std::string>(operand->literal) ||
                     std::holds_alternative<bool>(operand->literal) ||
                     std::holds_alternative<Null>(operand->literal));
                if (non_numeric_literal || operand->kind == ExprKind::Template ||
                    operand->kind == ExprKind::Array || operand->kind == ExprKind::Record) {
                    context.report("TESSERA_IR_TYPE",
                                   "the conversion `" + expr->id + "` needs a numeric operand",
                                   where);
                }
            }
        }
        for (const auto& arg : expr->operands) {
            require_expr(context, scope, locals, arg.get(), where, "an argument");
        }
        break;
    case ExprKind::Array:
        // An array literal (section 4): one operand per element. The element expressions are
        // validated like any other; lowering is what restricts them to literals where the subset
        // spec does (docs/specs/jsx-subset-v1.md section 8.4). The record allowance passes to the
        // elements, so an `Image sources` list (a record-value array in a node prop, #1299) accepts
        // its record elements; `validate_record_value` still checks each record's fields.
        for (const auto& item : expr->operands) {
            require_expr(context, scope, locals, item.get(), where, "an array element",
                         record_value_allowed);
        }
        break;
    case ExprKind::Record:
        // Section 4.3: a record value is allowed only as a `useState` initial, a prop default or a
        // field of another record value. Elsewhere it is a hard error and only its members would
        // take part, so the field values are not validated again here.
        if (is_predeclared_record(expr->type)) {
            // A payload record is framework data: it has no aggregate form anywhere.
            context.report("TESSERA_IR_UNSUPPORTED",
                           "the framework payload record `" + expr->type +
                               "` is not a project record and has no record value",
                           where);
            break;
        }
        if (!record_value_allowed) {
            context.report("TESSERA_IR_RECORD_VALUE",
                           "a record value is only a `useState` initial, a prop default or a field "
                           "of another record value (section 4.3)",
                           where);
            break;
        }
        validate_record_expr(context, scope, locals, *expr, nullptr, where);
        break;
    case ExprKind::OptionalField:
        // ADR-066 item 1: `a?.b`. One operand (the optional base) and a field name.
        if (expr->id.empty()) {
            context.report("TESSERA_IR_MALFORMED", "an optional field access needs a field name",
                           where);
        }
        operands(1, "an optional field access");
        break;
    case ExprKind::Coalesce:
        // ADR-066 item 1: `a ?? b`. Two operands: the optional value and the fallback.
        operands(2, "a coalesce");
        break;
    case ExprKind::ListFilter: {
        // ADR-066 item 3: `list.filter(item => <bool>)`. The item name is what the predicate binds,
        // so an empty one has nothing to bind, and the predicate is validated with the item as a
        // local — which is what makes `row.on` inside it resolve (issue #804). A filter's predicate
        // is an expression scope like a loop template's, so the list operand is validated with the
        // outer locals and the predicate with the inner ones.
        if (expr->id.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a list filter needs an item name", where);
        }
        if (expr->operands.size() != 2) {
            context.report("TESSERA_IR_MALFORMED", "a list filter needs 2 operand(s)", where);
        }
        if (!expr->operands.empty() && expr->operands[0]) {
            require_expr(context, scope, locals, expr->operands[0].get(), where, "an operand");
        }
        if (expr->operands.size() == 2 && !expr->id.empty() && expr->operands[1]) {
            LocalNames inner = locals;
            inner.push_back(expr->id);
            require_expr(context, scope, inner, expr->operands[1].get(), where,
                         "a filter predicate");
        }
        break;
    }
    case ExprKind::ListSlice:
        // ADR-066 item 3: `list.slice(start[, end])`. One or two bounds, and the list first.
        if (expr->operands.size() < 2 || expr->operands.size() > 3) {
            context.report("TESSERA_IR_MALFORMED",
                           "a list slice needs a list and one or two bounds", where);
        }
        for (const auto& operand : expr->operands) {
            require_expr(context, scope, locals, operand.get(), where, "a slice operand");
        }
        break;
    case ExprKind::ListConcat:
        // ADR-111 item 3: `[...a, x]`. At least one part; each part is a list expression (an
        // element is a one-element `array`, so nothing else is a part).
        if (expr->operands.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a list concat needs at least one part", where);
        }
        for (const auto& part : expr->operands) {
            require_expr(context, scope, locals, part.get(), where, "a concat part");
        }
        break;
    case ExprKind::ListMap: {
        // Issue #1533: `list.map(item => <value>)` in a value position. Like a filter's item, the
        // bindings are an expression scope: the list is validated with the outer locals and the
        // element expression with `id` (and `id2`, the index, when named) bound. The two names
        // must differ, or the index would shadow the item.
        if (expr->id.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a list map needs an item name", where);
        }
        if (!expr->id2.empty() && expr->id2 == expr->id) {
            context.report("TESSERA_IR_MALFORMED", "a list map's item and index are distinct names",
                           where);
        }
        if (expr->operands.size() != 2) {
            context.report("TESSERA_IR_MALFORMED", "a list map needs 2 operand(s)", where);
        }
        if (!expr->operands.empty() && expr->operands[0]) {
            require_expr(context, scope, locals, expr->operands[0].get(), where, "an operand");
        }
        if (expr->operands.size() == 2 && !expr->id.empty() && expr->operands[1]) {
            LocalNames inner = locals;
            inner.push_back(expr->id);
            if (!expr->id2.empty()) {
                inner.push_back(expr->id2);
            }
            require_expr(context, scope, inner, expr->operands[1].get(), where, "a map element");
        }
        break;
    }
    case ExprKind::ListReduce: {
        // Issue #1533: `list.reduce((acc, item) => <value>, init)`. The list and the initial
        // value are validated with the outer locals; the fold expression with `id` (the
        // accumulator) and `id2` (the item) bound, which must be distinct names. There is no
        // index binding: the IR carries two binding fields, so a three-parameter arrow is
        // rejected at lowering.
        if (expr->id.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a list reduce needs an accumulator name",
                           where);
        }
        if (expr->id2.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a list reduce needs an item name", where);
        }
        if (!expr->id.empty() && !expr->id2.empty() && expr->id2 == expr->id) {
            context.report("TESSERA_IR_MALFORMED",
                           "a list reduce's accumulator and item are distinct names", where);
        }
        if (expr->operands.size() != 3) {
            context.report("TESSERA_IR_MALFORMED", "a list reduce needs 3 operand(s)", where);
        }
        for (std::size_t i = 0; i < expr->operands.size() && i < 2; ++i) {
            if (expr->operands[i]) {
                require_expr(context, scope, locals, expr->operands[i].get(), where,
                             i == 0 ? "an operand" : "a reduce initial value");
            }
        }
        if (expr->operands.size() == 3 && !expr->id.empty() && !expr->id2.empty() &&
            expr->operands[2]) {
            LocalNames inner = locals;
            inner.push_back(expr->id);
            inner.push_back(expr->id2);
            require_expr(context, scope, inner, expr->operands[2].get(), where, "a reduce fold");
        }
        break;
    }
    case ExprKind::ListSort: {
        // Issue #1625: `list.sort(...)`. `op` is the mode: `default` takes only the list, `key`
        // binds one name for the key expression, and `less` binds two for the predicate. Like a
        // filter's item, the bindings are expression scopes: the list is validated with the outer
        // locals and the value with the inner ones.
        const bool is_default = expr->op == "default";
        const bool is_key = expr->op == "key";
        const bool is_less = expr->op == "less";
        if (!is_default && !is_key && !is_less) {
            context.report("TESSERA_IR_MALFORMED", "a list sort mode is `default`, `key` or `less`",
                           where);
        }
        if (expr->operands.size() != (is_default ? 1U : 2U)) {
            context.report("TESSERA_IR_MALFORMED",
                           is_default ? "a default list sort needs 1 operand"
                                      : "a list sort with a comparator needs 2 operands",
                           where);
        }
        if (!is_default && expr->id.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a list sort comparator needs an item name",
                           where);
        }
        if (is_less) {
            if (expr->id2.empty()) {
                context.report("TESSERA_IR_MALFORMED",
                               "a list sort comparator needs a second item name", where);
            } else if (expr->id2 == expr->id) {
                context.report("TESSERA_IR_MALFORMED",
                               "the two list sort comparator items are distinct names", where);
            }
        } else if (!expr->id2.empty()) {
            context.report("TESSERA_IR_MALFORMED", "only a `less` list sort binds a second item",
                           where);
        }
        if (!expr->operands.empty() && expr->operands[0]) {
            require_expr(context, scope, locals, expr->operands[0].get(), where, "an operand");
        }
        if (expr->operands.size() == 2 && !expr->id.empty() && expr->operands[1]) {
            LocalNames inner = locals;
            inner.push_back(expr->id);
            if (is_less && !expr->id2.empty()) {
                inner.push_back(expr->id2);
            }
            require_expr(context, scope, inner, expr->operands[1].get(), where,
                         is_key ? "a sort key" : "a sort comparator");
        }
        break;
    }
    case ExprKind::ListIndex: {
        // Issue #1610 (ADR-134): `list[i]`. Three operands (list, index, fallback); the fallback
        // is what makes the read total, so it is required, and it may be a record value (the zero
        // record of a record element). A literal index must be an int; a path is dotted names.
        if (expr->operands.size() != 3) {
            context.report("TESSERA_IR_MALFORMED",
                           "a list index needs 3 operands (list, index, fallback)", where);
        }
        for (std::size_t i = 0; i < expr->operands.size() && i < 3; ++i) {
            static constexpr const char* kWhat[] = {"an indexed list", "a list index",
                                                    "a list index fallback"};
            require_expr(context, scope, locals, expr->operands[i].get(), where, kWhat[i], i == 2);
        }
        if (expr->operands.size() > 1 && expr->operands[1] &&
            expr->operands[1]->kind == ExprKind::Literal &&
            !std::holds_alternative<std::int64_t>(expr->operands[1]->literal)) {
            context.report("TESSERA_IR_MALFORMED", "a literal list index must be an int", where);
        }
        if (!expr->operands.empty() && expr->operands[0]) {
            validate_list_index_path(context, scope, *expr->operands[0], expr->id, where);
        }
        if (!expr->id.empty()) {
            std::string_view rest = expr->id;
            while (true) {
                const std::size_t dot = rest.find('.');
                const std::string_view segment = rest.substr(0, dot);
                if (segment.empty() || !valid_type(segment) || contains(kPrimitiveTypes, segment) ||
                    is_numeric_type(segment)) {
                    context.report("TESSERA_IR_MALFORMED",
                                   "a list index field path is dotted member names", where);
                    break;
                }
                if (dot == std::string_view::npos) {
                    break;
                }
                rest = rest.substr(dot + 1);
            }
        }
        break;
    }
    case ExprKind::Message: {
        // Issue #1046: a catalog read. The id must be written, argument names must be distinct
        // identifiers (they are the pattern's placeholder names) and each value a valid expression.
        // Whether the id is in the catalog is a project-level check, not an IR one.
        if (expr->id.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a message read needs a message id", where);
        }
        for (std::size_t i = 0; i < expr->fields.size(); ++i) {
            const RecordField& field = expr->fields[i];
            if (field.name.empty() || field.name.find_first_of(" \t\n\r,{}") != std::string::npos) {
                context.report("TESSERA_IR_MALFORMED",
                               "a message argument name must be a non-empty word", where);
            }
            for (std::size_t j = 0; j < i; ++j) {
                if (expr->fields[j].name == field.name) {
                    context.report("TESSERA_IR_MALFORMED",
                                   "message argument `" + field.name + "` is written twice", where);
                    break;
                }
            }
            require_expr(context, scope, locals, field.value.get(), where, "a message argument");
        }
        break;
    }
    case ExprKind::RecordUpdate:
        // ADR-066 item 3: `{ ...record, field: value }`. The base is a ref id, so it must resolve;
        // the fields are checked against the record type like a record value's.
        if (expr->type.empty() || expr->id.empty()) {
            context.report("TESSERA_IR_MALFORMED",
                           "a record update needs a type and a base reference", where);
            break;
        }
        if (!reference_resolves(scope, locals, expr->id)) {
            context.report("TESSERA_IR_UNRESOLVED",
                           "record update base `" + expr->id + "` does not resolve", where);
        }
        validate_record_expr(context, scope, locals, *expr, nullptr, where);
        break;
    }
}

void validate_type(ValidationContext& context, const std::string& type, const SourceSpan& where) {
    validate_type(context, type, where, true);
}

void validate_type(ValidationContext& context, const std::string& type, const SourceSpan& where,
                   bool mark_used) {
    if (!valid_type(type)) {
        context.report("TESSERA_IR_UNSUPPORTED", "unsupported type `" + type + "`", where);
        return;
    }
    // Section 2.2: the shape is fine, so the identifier it names must be in the table. This is the
    // rule that replaces "any identifier is a record type" (the old section 11 limitation).
    validate_type_names(context, type, where, mark_used);
}

void validate_span(ValidationContext& context, const SourceSpan& span, const std::string& what) {
    const bool ordered =
        span.end_line > span.line || (span.end_line == span.line && span.end_column >= span.column);
    if (span.file.empty() || span.line == 0 || span.column == 0 || !ordered) {
        context.report("TESSERA_IR_SPAN",
                       what + " needs a source span with a file and a start " + "not after its end",
                       span);
    }
}

} // namespace tessera::compiler::ir
