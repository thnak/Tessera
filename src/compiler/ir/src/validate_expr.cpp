// SPDX-License-Identifier: MIT

// Expression, action, type and span checks (docs/specs/ir-v1.md sections 4, 8 and 9).

#include "tessera/compiler/ir/handler_type.hpp"
#include "validate_internal.hpp"
#include "validate_list_expr.hpp"
#include "validate_record_detail.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::ir {
namespace {

constexpr std::string_view kBinaryOps[] = {
    "+", "-", "*", "/", "%", "==", "!=", "<", "<=", ">", ">=", "&&", "||"};
constexpr std::string_view kUnaryOps[] = {"!", "-", "+", "typeof"};
// The calls whose operand count the validator fixes.
constexpr std::pair<std::string_view, std::size_t> kFixedArity[] = {
    {"maxOf", 1}, {"minOf", 1}, {"isArray", 1}, {"regexTest", 2}, {"hexToHsv", 2}, {"hsvToHex", 4}};
// ir-v1.md section 4.2. The string methods (ADR-066 item 3, plus `endsWith`/`includes` of ADR-100)
// each take their receiver as the first argument, so a method call and a function call are one
// shape.
constexpr std::string_view kFunctions[] = {
    "min", "max", "clamp", "abs", "floor", "ceil", "round", "toInt", "toFloat", "length",
    "formatNumber", "compare", "trim", "toUpperCase", "toLowerCase", "startsWith", "slice",
    "toFixed", "parseIntOr", "parseFloatOr", "endsWith", "includes", "unique", "qrPath",
    // ADR-111 item 4: the `map<string,V>` operations (ir-v1-expr.md section 4.2).
    "mapOf", "mapGet", "mapHas", "mapSet", "mapDelete", "mapKeys", "mapValues",
    // Issue #1884: list extrema from `Math.max(...list)` / `Math.min(...list)`, and
    // `/pattern/.test(text)`.
    "maxOf", "minOf", "regexTest",
    // The colour conversions of the colour picker.
    "hexToHsv", "hsvToHex",
    // ADR-140 section 2 (#1796): the array narrowing predicate (`Array.isArray`).
    "isArray",
    // ADR-140 section 3.3 (#1798): the interpreter standard-library calls. They are interpreted
    // tier only; codegen rejects them, and the evaluator implements them (ir-v1-expr.md 4.7).
    "arrayJoin", "valueAt", "valueIndexOf", "valueLastIndexOf", "valueConcat", "arrayFlat",
    "arrayReversed", "arrayToSpliced", "arrayWith", "arrayPush", "indexGet", "arrayMap",
    "arrayFilter", "arrayFind", "arrayFindIndex", "arrayFindLast", "arrayFindLastIndex",
    "arraySome", "arrayEvery", "arrayForEach", "arrayReduce", "arrayReduceRight", "arrayFlatMap",
    "arraySort", "arraySlice", "arrayFrom", "stringCharAt", "stringCharCodeAt",
    "stringFromCharCode", "stringPadStart", "stringPadEnd", "stringRepeat", "stringSubstring",
    "stringTrimStart", "stringTrimEnd", "stringSplit", "stringReplace", "stringReplaceAll",
    "stringFrom", "numberFrom", "numberParseInt", "numberParseFloat", "numberToString", "mathMax",
    "mathMin", "mathPow", "mathSqrt", "mathCbrt", "mathExp", "mathLog", "mathLog2", "mathLog10",
    "mathSin", "mathCos", "mathTan", "mathAsin", "mathAcos", "mathAtan", "mathAtan2", "mathHypot",
    "mathTrunc", "mathSign", "mathAcosh", "mathAsinh", "mathAtanh", "mathCosh", "mathSinh",
    "mathTanh", "mathExpm1", "mathLog1p", "mathFround", "mathClz32", "mathImul", "mathPi", "mathE",
    "mathLn2", "mathLn10", "mathLog2e", "mathLog10e", "mathSqrt1_2", "mathSqrt2", "mathRandom",
    "numberIsFinite", "numberIsNaN", "numberIsInteger", "numberIsSafeInteger",
    "numberMaxSafeInteger", "numberMinSafeInteger", "numberEpsilon", "numberMaxValue",
    "numberMinValue", "numberPositiveInfinity", "numberNegativeInfinity", "numberNaN", "objectOf",
    "objectMerge", "objectEntries", "objectFromEntries", "jsonParse", "jsonStringify", "dateNow",
    "dateFromMillis", "dateFromString", "dateFromFields", "dateUtc", "dateParse", "dateGetTime",
    "dateGetUTCFullYear", "dateGetUTCMonth", "dateGetUTCDate", "dateGetUTCDay", "dateGetUTCHours",
    "dateGetUTCMinutes", "dateGetUTCSeconds", "dateGetUTCMilliseconds", "dateToISOString",
    "dateToJSON", "dateGetTimezoneOffset", "intlFormatNumber", "intlFormatDate"};
// `element` is a named slot and `list<element>` an indexed one (ADR-131).
constexpr std::string_view kPrimitiveTypes[] = {
    "bool",     "int",     "float", "string", "color", "length",  "node_ref",
    "children", "element", "vec2",  "vec3",   "vec4",  "function"};

template<std::size_t N> bool contains(const std::string_view (&list)[N], std::string_view value) {
    return std::find(std::begin(list), std::end(list), value) != std::end(list);
}

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

bool is_local(const LocalNames& locals, std::string_view name) {
    return std::find(locals.begin(), locals.end(), name) != locals.end();
}

bool valid_type(std::string_view type);

// Splits the top-level comma-separated list inside a `tuple<...>` spelling; false when the list
// is empty, has an empty entry, or brackets do not balance.
bool split_tuple_elements(std::string_view body, std::vector<std::string_view>& out) {
    out.clear();
    int depth = 0;
    std::size_t start = 0;
    for (std::size_t i = 0; i < body.size(); ++i) {
        const char c = body[i];
        if (c == '<') {
            ++depth;
        } else if (c == '>') {
            if (depth == 0) {
                return false;
            }
            --depth;
        } else if (c == ',' && depth == 0) {
            if (i == start) {
                return false;
            }
            out.push_back(body.substr(start, i - start));
            start = i + 1;
        }
    }
    if (depth != 0 || start >= body.size()) {
        return false;
    }
    out.push_back(body.substr(start));
    return !out.empty();
}

bool valid_type(std::string_view type) {
    if (type.empty()) {
        return false;
    }
    if (contains(kPrimitiveTypes, type) || is_numeric_type(type) ||
        !callback_param_types(type).empty()) {
        return true;
    }
    // ADR-140 section 2 (#1796): `unknown` is the dynamic JSON value.
    if (type == "unknown") {
        return true;
    }
    if (is_handler_type(type)) {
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
    // ADR-140 section 2 (#1796): `tuple<T1,T2,...>` is the heterogeneous tuple type.
    constexpr std::string_view kTuplePrefix = "tuple<";
    if (starts_with(type, kTuplePrefix) && type.back() == '>') {
        std::vector<std::string_view> elements;
        if (!split_tuple_elements(
                type.substr(kTuplePrefix.size(), type.size() - kTuplePrefix.size() - 1),
                elements)) {
            return false;
        }
        return std::all_of(elements.begin(), elements.end(), valid_type);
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
        for (const auto& [name, arity] : kFixedArity) {
            if (expr->id == name && expr->operands.size() != arity) {
                context.report("TESSERA_IR_MALFORMED",
                               "`" + expr->id + "` needs exactly " + std::to_string(arity) +
                                   " operand(s)",
                               where);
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
    case ExprKind::ListFilter:
    case ExprKind::ListSlice:
    case ExprKind::ListConcat:
    case ExprKind::ListMap:
    case ExprKind::ListReduce:
    case ExprKind::ListFindIndex:
    case ExprKind::ListSort:
        validate_list_expr(context, scope, locals, *expr, where, record_value_allowed);
        break;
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
    case ExprKind::HandlerRef:
        // Issue #1612: a handler reference is a provider value only; the provider and record value
        // checks validate it against the context's handler type.
        context.report("TESSERA_IR_UNSUPPORTED",
                       "a handler reference is only valid as a context provider value or a "
                       "handler field of a record value",
                       where);
        break;
    case ExprKind::RecordUpdate:
        // ADR-066 item 3: `{ ...record, field: value }`. The base is a ref id, so it must resolve;
        // the fields are checked against the record type like a record value's.
        validate_record_update_expr(context, scope, locals, *expr, nullptr, where);
        break;
    case ExprKind::TypeGuard: {
        // ADR-140 section 2 (#1796): `guard(value)` binds `id` in the predicate's own scope.
        if (expr->id.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a type guard needs a parameter binding", where);
        }
        if (expr->operands.size() != 2) {
            context.report("TESSERA_IR_MALFORMED", "a type guard needs 2 operand(s)", where);
            for (const auto& operand : expr->operands) {
                require_expr(context, scope, locals, operand.get(), where, "an operand");
            }
            break;
        }
        require_expr(context, scope, locals, expr->operands[0].get(), where, "a type guard value");
        LocalNames inner = locals;
        if (!expr->id.empty()) {
            inner.push_back(expr->id);
        }
        require_expr(context, scope, inner, expr->operands[1].get(), where,
                     "a type guard predicate");
        break;
    }
    case ExprKind::CheckCast:
        // ADR-140 section 2 (#1796): a checked cast to a declared type.
        if (expr->type.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a checked cast needs a target type", where);
        } else {
            validate_type(context, expr->type, where, true);
        }
        operands(1, "a checked cast");
        break;
    case ExprKind::Lambda:
    case ExprKind::Invoke:
    case ExprKind::ComponentRef:
    case ExprKind::Element:
        // ADR-140 sections 3.1 and 3.2 (#1797): function values, invocation, component references
        // and JSX element values (validate_function_expr.cpp).
        validate_function_expr(context, scope, locals, *expr, where);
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
