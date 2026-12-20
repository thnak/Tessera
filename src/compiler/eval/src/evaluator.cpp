// SPDX-License-Identifier: MIT

#include "operators.hpp"
#include "tessera/compiler/eval/evaluator.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>
#include <variant>

namespace tessera::compiler::eval {
namespace {

using detail::fail;

std::expected<Value, EvalError> literal_value(const ir::LiteralValue& literal) {
    if (const bool* flag = std::get_if<bool>(&literal)) {
        return Value::of_bool(*flag);
    }
    if (const std::int64_t* integer = std::get_if<std::int64_t>(&literal)) {
        if (*integer < std::numeric_limits<std::int32_t>::min() ||
            *integer > std::numeric_limits<std::int32_t>::max()) {
            return fail("TESSERA_IR_EVAL_LITERAL_RANGE",
                        "the int literal " + std::to_string(*integer) + " does not fit 32 bits");
        }
        return Value::of_int(static_cast<std::int32_t>(*integer));
    }
    if (const double* number = std::get_if<double>(&literal)) {
        return Value::of_float(*number);
    }
    if (const std::string* text = std::get_if<std::string>(&literal)) {
        return Value::of_string(*text);
    }
    return Value::null();
}

bool has_operands(const ir::Expr& expr, std::size_t count) {
    return expr.operands.size() == count &&
           std::all_of(expr.operands.begin(), expr.operands.end(),
                       [](const ir::ExprPtr& operand) { return operand != nullptr; });
}

std::unexpected<EvalError> malformed(std::string_view what) {
    return fail("TESSERA_IR_EVAL_MALFORMED", std::string(what));
}

} // namespace

std::expected<Value, EvalError> Evaluator::evaluate(const ir::Expr& expr, const Scope& scope) {
    return eval(expr, scope, 0);
}

void Evaluator::report_modulo_zero(const ir::Expr& expr) {
    if (reported_.insert(&expr).second) {
        diagnostics_.push_back({"TESSERA_IR_INT_MODULO_ZERO",
                                "`" + expr.op + "` with a zero int divisor; the result is 0"});
    }
}

std::expected<Value, EvalError> Evaluator::eval(const ir::Expr& expr, const Scope& scope,
                                                std::size_t depth) {
    if (depth > kMaxDepth || (budget_.max_depth != 0 && depth > budget_.max_depth)) {
        const bool budgeted = budget_.max_depth != 0 && budget_.max_depth < kMaxDepth;
        return fail("TESSERA_IR_EVAL_DEPTH",
                    budgeted ? "the expression nests deeper than the budget allows"
                             : "the expression nests deeper than the evaluator allows");
    }
    switch (expr.kind) {
    case ir::ExprKind::Literal:
        return literal_value(expr.literal);
    case ir::ExprKind::Ref: {
        const auto found = scope.find(expr.id);
        if (found != scope.end()) {
            return found->second;
        }
        // A dotted read into a record (ADR-051 slice 5) or a dynamic value (ADR-140 section 2):
        // `state.count` is one ref id, so the longest scope prefix wins and the rest is a member
        // path. Without this a record would be unusable -- the IR has no separate member-access
        // expression, so the dot is part of the id (ir-v1-expr.md section 4.3, "dotted
        // members"). Walk the segments so a JSON object's nested member (`data.user.name`) reads
        // through as well as a record's single level.
        std::size_t dot = expr.id.rfind('.');
        while (dot != std::string::npos) {
            const auto base = scope.find(expr.id.substr(0, dot));
            if (base != scope.end()) {
                Value current = base->second;
                std::string_view rest = std::string_view(expr.id).substr(dot + 1);
                while (!rest.empty()) {
                    const std::size_t next = rest.find('.');
                    const std::string_view segment = rest.substr(0, next);
                    if (const Record* record = current.as_record()) {
                        const Value* member = record->find(segment);
                        if (member == nullptr) {
                            return fail("TESSERA_IR_EVAL_UNKNOWN_REF",
                                        "`" + expr.id + "` names no member of record `" +
                                            record->type + "`");
                        }
                        current = *member;
                    } else if (const JsonValue* object = current.as_json();
                               object != nullptr && object->kind == JsonValue::Kind::Object) {
                        const Value* member = object->find(segment);
                        if (member == nullptr) {
                            return fail("TESSERA_IR_EVAL_UNKNOWN_REF",
                                        "`" + expr.id + "` names no member of the JSON object");
                        }
                        current = *member;
                    } else if (const MapValue* map = current.as_map()) {
                        const Value* member = map->find(segment);
                        if (member == nullptr) {
                            return Value::null();
                        }
                        current = *member;
                    } else {
                        return fail("TESSERA_IR_EVAL_TYPE", "`" + expr.id + "` reads a field of " +
                                                                std::string(type_name(current)) +
                                                                ", not a record or object");
                    }
                    rest =
                        next == std::string_view::npos ? std::string_view() : rest.substr(next + 1);
                }
                return current;
            }
            dot = dot == 0 ? std::string_view::npos : expr.id.rfind('.', dot - 1);
        }
        return unresolved_ref(expr, scope);
    }
    case ir::ExprKind::Binary:
        return eval_binary(expr, scope, depth);
    case ir::ExprKind::Unary: {
        if (!has_operands(expr, 1)) {
            return malformed("a unary expression needs one operand");
        }
        auto value = eval(*expr.operands[0], scope, depth + 1);
        if (!value) {
            return value;
        }
        return detail::apply_unary(expr.op, *value);
    }
    case ir::ExprKind::Conditional: {
        if (!has_operands(expr, 3)) {
            return malformed("a conditional needs three operands");
        }
        auto test = eval(*expr.operands[0], scope, depth + 1);
        if (!test) {
            return test;
        }
        const bool* flag = test->as_bool();
        if (flag == nullptr) {
            return fail("TESSERA_IR_EVAL_TYPE",
                        "a conditional test must be a bool, got " + std::string(type_name(*test)));
        }
        // Only the chosen branch runs, so the other cannot report a diagnostic or an error.
        return eval(*expr.operands[*flag ? 1 : 2], scope, depth + 1);
    }
    case ir::ExprKind::Template:
        return eval_template(expr, scope, depth);
    case ir::ExprKind::OptionalField: {
        // ADR-066 item 1: `a?.b`: null for an absent base (it short-circuits), else the field.
        if (!has_operands(expr, 1)) {
            return malformed("an optional field access needs one operand");
        }
        auto base = eval(*expr.operands[0], scope, depth + 1);
        if (!base) {
            return base;
        }
        if (base->is_null()) {
            return Value::null();
        }
        if (const Record* record = base->as_record()) {
            if (const Value* member = record->find(expr.id)) {
                return *member;
            }
            return fail("TESSERA_IR_EVAL_UNKNOWN_REF",
                        "`" + expr.id + "` names no member of record `" + record->type + "`");
        }
        if (const JsonValue* object = base->as_json();
            object != nullptr && object->kind == JsonValue::Kind::Object) {
            if (const Value* member = object->find(expr.id)) {
                return *member;
            }
            return Value::null();
        }
        if (const JsonValue* array = base->as_json();
            array != nullptr && array->kind == JsonValue::Kind::Array && expr.id == "length") {
            return Value::of_int(static_cast<std::int32_t>(array->items.size()));
        }
        if (const JsonValue* text = base->as_json();
            text != nullptr && text->kind == JsonValue::Kind::String && expr.id == "length") {
            return Value::of_int(static_cast<std::int32_t>(text->text.size()));
        }
        if (const MapValue* map = base->as_map()) {
            if (const Value* member = map->find(expr.id)) {
                return *member;
            }
            return Value::null();
        }
        return fail("TESSERA_IR_EVAL_TYPE", "`?." + expr.id + "` reads a field of a " +
                                                std::string(type_name(*base)) +
                                                ", which is not a record or object");
    }
    case ir::ExprKind::Coalesce: {
        // ADR-066 item 1: `a ?? b`. Only the chosen side runs, so the other cannot report a
        // diagnostic or an error, exactly as for a conditional.
        if (!has_operands(expr, 2)) {
            return malformed("a coalesce needs two operands");
        }
        auto value = eval(*expr.operands[0], scope, depth + 1);
        if (!value) {
            return value;
        }
        if (!value->is_null()) {
            return value;
        }
        return eval(*expr.operands[1], scope, depth + 1);
    }
    case ir::ExprKind::ListFilter: // ADR-066 item 3 (evaluator_list.cpp)
        return eval_list_filter(expr, scope, depth);
    case ir::ExprKind::ListSlice: {
        // ADR-066 item 3: `list.slice(start[, end])`. The bounds are clamped to the list, as in
        // JavaScript: a negative or oversized bound is not an error.
        if (expr.operands.size() < 2 || expr.operands.size() > 3) {
            return malformed("a list slice needs a list and one or two bounds");
        }
        auto list = eval(*expr.operands[0], scope, depth + 1);
        if (!list) {
            return list;
        }
        const List* items = list->as_list();
        if (items == nullptr) {
            return fail("TESSERA_IR_EVAL_TYPE",
                        "`slice` needs a list, got " + std::string(type_name(*list)));
        }
        const auto bound = [&](std::size_t index,
                               std::int64_t fallback) -> std::expected<std::int64_t, EvalError> {
            if (index >= expr.operands.size()) {
                return fallback;
            }
            auto value = eval(*expr.operands[index], scope, depth + 1);
            if (!value) {
                return std::unexpected(std::move(value.error()));
            }
            const std::int32_t* integer = value->as_int();
            if (integer == nullptr) {
                return fail("TESSERA_IR_EVAL_TYPE", "a `slice` bound must be an int, got " +
                                                        std::string(type_name(*value)));
            }
            return static_cast<std::int64_t>(*integer);
        };
        auto start = bound(1, 0);
        if (!start) {
            return std::unexpected(std::move(start.error()));
        }
        auto end = bound(2, static_cast<std::int64_t>(items->size()));
        if (!end) {
            return std::unexpected(std::move(end.error()));
        }
        const auto size = static_cast<std::int64_t>(items->size());
        const std::int64_t from = std::clamp<std::int64_t>(*start, 0, size);
        const std::int64_t to = std::clamp<std::int64_t>(*end, from, size);
        List kept(items->begin() + from, items->begin() + to);
        return Value::of_list(std::move(kept));
    }
    case ir::ExprKind::ListSort:
        return eval_list_sort(expr, scope, depth);
    case ir::ExprKind::ListMap: // issue #1533: the value form (evaluator_list.cpp)
        return eval_list_map(expr, scope, depth);
    case ir::ExprKind::ListReduce: // issue #1533: the fold (evaluator_list.cpp)
        return eval_list_reduce(expr, scope, depth);
    case ir::ExprKind::ListFindIndex: // issue #1884: the index (evaluator_list.cpp)
        return eval_list_find_index(expr, scope, depth);
    case ir::ExprKind::ListIndex: // issue #1610: in range, else the fallback (evaluator_list.cpp)
        return eval_list_index(expr, scope, depth);
    case ir::ExprKind::ListConcat:
        return eval_list_concat(expr, scope, depth);
    case ir::ExprKind::Message: // the installed resolver, else the visible id (issues #1046, #1105)
        return eval_message(expr, scope, depth);
    case ir::ExprKind::HandlerRef:
        return fail("TESSERA_IR_EVAL_UNSUPPORTED",
                    "a handler reference is resolved at compile time, not evaluated");
    case ir::ExprKind::RecordUpdate: {
        // ADR-066 item 3: `{ ...record, field: value }`. The base is copied and the written fields
        // replace their members, so the result keeps the record's member order.
        auto base = eval(*ir::make_ref(expr.id), scope, depth + 1);
        if (!base) {
            return base;
        }
        const Record* record = base->as_record();
        if (record == nullptr) {
            return fail("TESSERA_IR_EVAL_TYPE", "a record update needs a record base, got " +
                                                    std::string(type_name(*base)));
        }
        Record updated = *record;
        for (const ir::RecordField& field : expr.fields) {
            if (!field.value) {
                return malformed("record update field `" + field.name + "` has no value");
            }
            auto value = eval(*field.value, scope, depth + 1);
            if (!value) {
                return value;
            }
            bool replaced = false;
            for (RecordField& existing : updated.fields) {
                if (existing.name == field.name) {
                    existing.value = std::move(*value);
                    replaced = true;
                    break;
                }
            }
            if (!replaced) {
                return fail("TESSERA_IR_EVAL_UNKNOWN_REF", "`" + field.name +
                                                               "` names no member of record `" +
                                                               record->type + "`");
            }
        }
        return Value::of_record(std::move(updated));
    }
    case ir::ExprKind::TypeGuard: // ADR-140 section 2 (#1796)
        return eval_type_guard(expr, scope, depth);
    case ir::ExprKind::CheckCast: // ADR-140 section 2 (#1796)
        return eval_check_cast(expr, scope, depth);
    case ir::ExprKind::Lambda: // ADR-140 section 3.1 (#1797)
        return eval_lambda(expr, scope, depth);
    case ir::ExprKind::Invoke: // ADR-140 section 3.1 (#1797)
        return eval_invoke(expr, scope, depth);
    case ir::ExprKind::ComponentRef: // ADR-140 section 3.2 (#1797)
        return eval_component_ref(expr);
    case ir::ExprKind::Element: { // ADR-140 section 3.1/3.2 (#1797)
        if (!expr.element) {
            return malformed("an element value has no node template");
        }
        if (auto charged = charge_step(); !charged) {
            return std::unexpected(std::move(charged.error()));
        }
        ElementValue element;
        element.node = expr.element.get();
        element.captured.reserve(scope.size());
        for (const auto& [name, value] : scope) {
            element.captured.emplace_back(name, value);
        }
        std::sort(element.captured.begin(), element.captured.end(),
                  [](const auto& left, const auto& right) { return left.first < right.first; });
        return Value::of_element(std::move(element));
    }
    case ir::ExprKind::Call:
        return eval_call(expr, scope, depth);
    case ir::ExprKind::Array: {
        List items;
        items.reserve(expr.operands.size());
        for (const ir::ExprPtr& operand : expr.operands) {
            if (!operand) {
                return malformed("an array element is missing");
            }
            auto item = eval(*operand, scope, depth + 1);
            if (!item) {
                return item;
            }
            items.push_back(std::move(*item));
        }
        return Value::of_list(std::move(items));
    }
    case ir::ExprKind::Record: {
        // ADR-051 slice 5: a record value evaluates to a `Record` whose fields are in the IR's
        // member order. The evaluator has no type table, so it does not re-check the field set --
        // the IR validator already did that against `types` (ir-v1-expr.md section 4.3) -- and it
        // keeps the declared type name so a dotted read and a diagnostic can both name it.
        Record record;
        record.type = expr.type;
        record.fields.reserve(expr.fields.size());
        for (const ir::RecordField& field : expr.fields) {
            if (!field.value) {
                return malformed("record `" + expr.type + "` field `" + field.name +
                                 "` has no value");
            }
            auto value = eval(*field.value, scope, depth + 1);
            if (!value) {
                return value;
            }
            record.fields.push_back(RecordField{field.name, std::move(*value)});
        }
        return Value::of_record(std::move(record));
    }
    }
    return malformed("unknown expression kind");
}

std::expected<Value, EvalError> Evaluator::eval_binary(const ir::Expr& expr, const Scope& scope,
                                                       std::size_t depth) {
    if (!has_operands(expr, 2)) {
        return malformed("a binary expression needs two operands");
    }
    auto left = eval(*expr.operands[0], scope, depth + 1);
    if (!left) {
        return left;
    }
    if (expr.op == "&&" || expr.op == "||") {
        const bool* lhs = left->as_bool();
        if (lhs == nullptr) {
            return fail("TESSERA_IR_EVAL_TYPE",
                        "`" + expr.op + "` needs bools, got " + std::string(type_name(*left)));
        }
        const bool decided = expr.op == "&&" ? !*lhs : *lhs;
        if (decided) {
            return Value::of_bool(*lhs); // short circuit: the right side never runs
        }
        auto right = eval(*expr.operands[1], scope, depth + 1);
        if (!right) {
            return right;
        }
        if (right->as_bool() == nullptr) {
            return fail("TESSERA_IR_EVAL_TYPE",
                        "`" + expr.op + "` needs bools, got " + std::string(type_name(*right)));
        }
        return Value::of_bool(*right->as_bool());
    }
    auto right = eval(*expr.operands[1], scope, depth + 1);
    if (!right) {
        return right;
    }
    bool modulo_zero = false;
    auto result = detail::apply_binary(expr.op, *left, *right, modulo_zero);
    if (modulo_zero) {
        report_modulo_zero(expr);
    }
    return result;
}

std::expected<Value, EvalError> Evaluator::eval_template(const ir::Expr& expr, const Scope& scope,
                                                         std::size_t depth) {
    // ADR-140 section 3.3 (#1798): a template literal is budgeted like a built-in — one step per
    // part, and the accumulated text is checked against `max_value_bytes` before it grows, so a
    // long template stops at the budget instead of allocating it first.
    std::string text;
    auto append = [&](std::string_view piece) -> std::expected<void, EvalError> {
        if (budget_.max_value_bytes != 0 && text.size() + piece.size() > budget_.max_value_bytes) {
            return std::unexpected(
                EvalError{"TESSERA_IR_EVAL_BUDGET",
                          "the template result would hold more bytes than the budget allows"});
        }
        text.append(piece);
        return {};
    };
    for (const ir::TemplatePart& part : expr.parts) {
        if (auto charged = charge_step(); !charged) {
            return std::unexpected(std::move(charged.error()));
        }
        if (!part.expr) {
            if (auto appended = append(part.text); !appended) {
                return std::unexpected(std::move(appended.error()));
            }
            continue;
        }
        auto value = eval(*part.expr, scope, depth + 1);
        if (!value) {
            return value;
        }
        auto piece = detail::template_text(*value);
        if (!piece) {
            return std::unexpected(std::move(piece.error()));
        }
        if (auto appended = append(*piece); !appended) {
            return std::unexpected(std::move(appended.error()));
        }
    }
    return Value::of_string(std::move(text));
}

std::expected<Value, EvalError> Evaluator::eval_call(const ir::Expr& expr, const Scope& scope,
                                                     std::size_t depth) {
    std::vector<Value> args;
    args.reserve(expr.operands.size());
    for (const ir::ExprPtr& operand : expr.operands) {
        if (!operand) {
            return malformed("a call argument is missing");
        }
        auto value = eval(*operand, scope, depth + 1);
        if (!value) {
            return value;
        }
        args.push_back(std::move(*value));
    }
    // ADR-140 section 3.3 (#1798): every built-in call counts against the budget (one step plus
    // any element operations it reports), and its result must fit the value-byte cap.
    if (auto charged = charge_step(); !charged) {
        return std::unexpected(std::move(charged.error()));
    }
    if (auto special = eval_stdlib_call(expr.id, args, depth)) {
        if (!*special) {
            return std::unexpected(std::move(special->error()));
        }
        Value result = std::move(**special);
        auto fits = check_value_budget(expr.id, result);
        if (!fits) {
            return std::unexpected(std::move(fits.error()));
        }
        return result;
    }
    auto result = detail::call_function(expr.id, args);
    if (!result) {
        return result;
    }
    if (auto fits = check_value_budget(expr.id, *result); !fits) {
        return std::unexpected(std::move(fits.error()));
    }
    return result;
}

} // namespace tessera::compiler::eval
