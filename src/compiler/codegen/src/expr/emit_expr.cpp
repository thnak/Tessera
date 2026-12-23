// SPDX-License-Identifier: MIT

// IR expressions -> C++ source text (docs/design/codegen.md "Expression emission").
//
// Every kind that has no correct C++ spelling yet is rejected with TESSERA_CODEGEN_UNSUPPORTED
// instead of emitting code that does not compile or silently changes semantics. The type table
// (compiler slice 4) is what will lift the deferred kinds (`%`, mixed record fields, text
// templates with substitutions).
//
// Naming and literal spelling live in `emit_expr_names.cpp`, and the action emitter in
// `emit_expr_actions.cpp` (issue #327: this file had grown past the 500-line hard limit).

#include "core/emit_common.hpp"
#include "emit_expr.hpp"
#include "emit_expr_calls.hpp"
#include "expr_hoist.hpp"
#include "tessera/compiler/ir/handler_type.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

ExprEmission fail(std::string message) {
    return ExprEmission{"", std::move(message)};
}

// One operand of a string `+` as a std::string (issue #1745): a text operand keeps its emission
// except a bare string literal, which is a `const char*` and must become a std::string before it
// meets an int or another literal; a non-text operand formats through the per-file `format_value`
// helpers the template substitutions use, so a concatenation and a template agree byte for byte.
std::string as_concat_operand(const ir::Expr& expr, const ExprEmission& emitted, bool text,
                              const ir::Component& component, const LocalBindings& locals) {
    if (text) {
        if (expr.kind == ir::ExprKind::Literal) {
            return "std::string(" + emitted.text + ")";
        }
        return emitted.text;
    }
    (void)component;
    (void)locals;
    return "format_value(" + emitted.text + ")";
}

// `%` (#1887 slice 4, ir-v1-expr.md section 4.1): the remainder of two `int` operands has the sign
// of the left one, as in C++. A float operand is rejected (the owner decision of 2026-12-16: there
// is no
// `%` on `float`/`double`); a literal zero divisor is an error. The other divisors stay total, as
// section 4.1 requires: `x % 0` and `x % -1` give 0 (the latter also keeps INT_MIN % -1, which is
// undefined behaviour in C++, defined). A non-literal divisor therefore goes through a small lambda
// that evaluates each operand once. The once-per-session `TESSERA_IR_INT_MODULO_ZERO` diagnostic of
// the evaluator is not emitted by generated code yet.
ExprEmission emit_remainder(const ir::Expr& expr, const ExprEmission& left,
                            const ExprEmission& right, const ir::Component& component,
                            const LocalBindings& locals, std::span<const ir::RecordType> records) {
    const std::optional<TextValueType> left_type =
        infer_type(*expr.operands[0], component, records, locals);
    const std::optional<TextValueType> right_type =
        infer_type(*expr.operands[1], component, records, locals);
    if (left_type != TextValueType::Int || right_type != TextValueType::Int) {
        return fail("`%` needs two int operands; a float operand, or an operand whose type is not "
                    "known here, is rejected (convert with toInt)");
    }
    const ir::Expr& divisor = *expr.operands[1];
    if (divisor.kind == ir::ExprKind::Literal) {
        const auto* value = std::get_if<std::int64_t>(&divisor.literal);
        if (value != nullptr && *value == 0) {
            return fail("`%` by a literal zero");
        }
        if (value != nullptr && *value != -1) {
            return ExprEmission{"(" + left.text + " % " + right.text + ")", {}};
        }
    }
    return ExprEmission{"([](int numerator, int denominator) { return denominator == 0 || "
                        "denominator == -1 ? 0 : numerator % denominator; })(" +
                            left.text + ", " + right.text + ")",
                        {}};
}

// `int / int` (#1887 slice 5). A literal divisor other than 0 and -1 cannot trap or overflow, so it
// is the plain operator; a literal zero is an error as in C++; anything else goes through a lambda
// that evaluates each operand once and defines the two cases C++ leaves undefined.
ExprEmission emit_int_division(const ir::Expr& expr, const ExprEmission& left,
                               const ExprEmission& right) {
    const ir::Expr& divisor = *expr.operands[1];
    if (divisor.kind == ir::ExprKind::Literal) {
        const auto* value = std::get_if<std::int64_t>(&divisor.literal);
        if (value != nullptr && *value == 0) {
            return fail("`/` by a literal zero");
        }
        if (value != nullptr && *value != -1) {
            return ExprEmission{"(" + left.text + " / " + right.text + ")", {}};
        }
    }
    return ExprEmission{
        "([](int numerator, int denominator) { return denominator == 0 ? 0 : denominator == -1 ? "
        "static_cast<int>(0U - static_cast<unsigned>(numerator)) : numerator / denominator; })(" +
            left.text + ", " + right.text + ")",
        {}};
}

} // namespace

namespace {

ExprEmission emit_expr_direct(const ir::Expr& expr, const ir::Component& component,
                              const LocalBindings& locals, std::span<const ir::RecordType> records);

} // namespace

// A large pure subtree with no loop or payload locals becomes a call of a generated member
// function while a hoister is active (expr_hoist.hpp); everything else is spelled in place.
ExprEmission emit_expr(const ir::Expr& expr, const ir::Component& component,
                       const LocalBindings& locals, std::span<const ir::RecordType> records) {
    if (ExprHoister* hoister = active_hoister(); hoister != nullptr && locals.empty()) {
        if (std::optional<ExprEmission> hoisted = hoister->hoist(
                expr, [&] { return emit_expr_direct(expr, component, locals, records); },
                [&] { return infer_type(expr, component, records, locals); })) {
            return *std::move(hoisted);
        }
    }
    return emit_expr_direct(expr, component, locals, records);
}

namespace {

const LocalBinding* key_target(const ir::Expr& expr, const LocalBindings& locals) {
    const LocalBinding* local =
        expr.kind == ir::ExprKind::Ref ? find_local(locals, expr.id) : nullptr;
    return local != nullptr && local->ir_type == "KeyTarget" ? local : nullptr;
}

ExprEmission emit_expr_direct(const ir::Expr& expr, const ir::Component& component,
                              const LocalBindings& locals,
                              std::span<const ir::RecordType> records) {
    (void)component;
    switch (expr.kind) {
    case ir::ExprKind::Literal:
        return ExprEmission{literal_text(expr.literal), {}};
    case ir::ExprKind::Ref: {
        if (const LocalBinding* local = find_local(locals, expr.id)) {
            if (!local->error.empty()) {
                return fail(local->error);
            }
            if (local->payload_base) {
                return fail("payload record `" + local->ir_type +
                            "` is not a value; read one of its fields or pass it to a callback "
                            "prop");
            }
            return ExprEmission{local->cpp, {}};
        }
        // A resource (ADR-067 item 1, issue #1525): `res::<name>.status|data|error`.
        if (expr.id.rfind("res::", 0) == 0) {
            return emit_resource_ref(expr.id, component);
        }
        // A service observable (ADR-050 open question 6): `obs::<name>` reads the generated value
        // accessor, which returns the observable's live value (the zero value before attach), and
        // `obs::<name>.<field>` reads a field of a record-typed one.
        if (expr.id.rfind("obs::", 0) == 0) {
            const std::size_t dot = expr.id.find('.');
            std::string stem = member_name(expr.id.substr(0, dot));
            return ExprEmission{
                stem + "value()" + (dot == std::string::npos ? "" : expr.id.substr(dot)), {}};
        }
        // A behavior output (ADR-064 item 7, behavior-hooks-v1.md section 5): `beh::<name>.<field>`
        // reads the generated accessor `<member><field>()`, which returns the manifest default
        // before the first attach and after detach. The dotted form is the only valid shape, so a
        // bare `beh::<name>` is an error rather than a member read.
        if (expr.id.rfind("beh::", 0) == 0) {
            const std::size_t dot = expr.id.find('.');
            if (dot == std::string::npos) {
                return fail("behavior `" + expr.id + "` is a record; read one of its outputs (`" +
                            expr.id + ".<field>`)");
            }
            const std::string base = expr.id.substr(0, dot);
            const std::string field = expr.id.substr(dot + 1);
            return ExprEmission{member_name(base) + field + "()", {}};
        }
        if (const std::size_t dot = expr.id.find('.'); dot != std::string::npos) {
            // A dotted read of a loop item's record field (`row.name`): the loop local's C++ name
            // plus the field path is exactly the aggregate member the item scope reads. The IR has
            // no member-access expression, so the dot is part of the id, as for a record cell. A
            // primitive element type (a type with a printable form) has no field, so it stays an
            // error.
            const std::string_view local = std::string_view(expr.id).substr(0, dot);
            if (const LocalBinding* binding = find_local(locals, local); binding != nullptr) {
                if (!binding->error.empty()) {
                    return fail(binding->error);
                }
                if (binding->payload_base) {
                    return fail("payload field `" + expr.id + "` of `" + binding->ir_type +
                                "` is not readable in a handler expression");
                }
                if (text_value_type(binding->ir_type).has_value()) {
                    return fail("`" + expr.id + "` reads a field of a primitive loop item");
                }
                return ExprEmission{binding->cpp + std::string(expr.id.substr(dot)), {}};
            }
            // ADR-066 item 4: a dotted read into a record-typed cell. The IR has no member-access
            // expression, so the dot is part of the id (ir-v1-expr.md section 4.3, "dotted
            // members"): the generated member name of the base plus the field path is exactly the
            // C++ the generated aggregate uses, so `state::state.count` is `state_state_.count`.
            const std::string_view base = std::string_view(expr.id).substr(0, dot);
            const std::size_t split = base.find("::");
            if (split == std::string_view::npos || !member_prefix(base.substr(0, split + 2))) {
                return fail("record field `" + expr.id + "` does not name a declared cell or prop");
            }
            return ExprEmission{member_name(base) + std::string(expr.id.substr(dot)), {}};
        }
        const std::size_t split = expr.id.find("::");
        if (split == std::string::npos || !member_prefix(expr.id.substr(0, split + 2))) {
            return fail("unsupported reference `" + expr.id +
                        "`; a local is only visible inside the list template that binds it");
        }
        return ExprEmission{member_name(expr.id), {}};
    }
    case ir::ExprKind::Binary: {
        if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
            return fail("a binary expression needs two operands");
        }
        if (expr.op == "==" || expr.op == "!=") {
            // `e.key == "Escape"` (issue #236): the C++ payload carries a key code, not the W3C
            // string, so the comparison goes through `key_is`.
            for (std::size_t side = 0; side < 2; ++side) {
                const ir::Expr& key = *expr.operands[side];
                const ir::Expr& name = *expr.operands[1 - side];
                const LocalBinding* local =
                    key.kind == ir::ExprKind::Ref ? find_local(locals, key.id) : nullptr;
                if (local == nullptr || local->ir_type != "KeyName") {
                    continue;
                }
                const auto* text = name.kind == ir::ExprKind::Literal
                                       ? std::get_if<std::string>(&name.literal)
                                       : nullptr;
                if (text == nullptr) {
                    return fail("`" + key.id + "` can only be compared with a string literal");
                }
                return ExprEmission{std::string(expr.op == "!=" ? "(!" : "(") +
                                        "tessera::ui::key_is(" + local->cpp + ", " +
                                        escape_string(*text) + "))",
                                    {}};
            }
            // `e.target === e.currentTarget`: the payload records whether the handler's node is
            // the event's target.
            const LocalBinding* left_node = key_target(*expr.operands[0], locals);
            const LocalBinding* right_node = key_target(*expr.operands[1], locals);
            if (left_node != nullptr && right_node != nullptr && left_node != right_node &&
                left_node->cpp == right_node->cpp) {
                return ExprEmission{
                    std::string(expr.op == "!=" ? "(!" : "(") + left_node->cpp + ".at_target)", {}};
            }
        }
        ExprEmission left = emit_expr(*expr.operands[0], component, locals, records);
        if (!left.error.empty()) {
            return left;
        }
        ExprEmission right = emit_expr(*expr.operands[1], component, locals, records);
        if (!right.error.empty()) {
            return right;
        }
        if (expr.op == "%") {
            return emit_remainder(expr, left, right, component, locals, records);
        }
        if (expr.op == "/") {
            // `int / int` is C++ integer division (#1887 slice 5): it truncates toward zero, a zero
            // divisor gives 0 and INT_MIN / -1 wraps, as the evaluator does. Any other operand
            // pair keeps the float division of ir-v1 section 4.1.
            if (infer_type(*expr.operands[0], component, records, locals) == TextValueType::Int &&
                infer_type(*expr.operands[1], component, records, locals) == TextValueType::Int) {
                return emit_int_division(expr, left, right);
            }
            return ExprEmission{"(static_cast<double>(" + left.text + ") / static_cast<double>(" +
                                    right.text + "))",
                                {}};
        }
        if (expr.op == "+") {
            // `+` with a string on either side concatenates (ir-v1-expr.md section 4.1, issues
            // #1250 and #1745): the JS rule, so the two operands may be typed differently and a
            // chain like `"translateX(" + toInt(x) + "%)"` nests text and number operands. Every
            // operand is made a std::string before the `+` (see `as_concat_operand`): a bare
            // `const char*` literal can meet neither an int nor another literal in generated C++.
            const bool left_text = string_operand(*expr.operands[0], component, locals);
            const bool right_text = string_operand(*expr.operands[1], component, locals);
            if (left_text || right_text) {
                return ExprEmission{
                    "(" + as_concat_operand(*expr.operands[0], left, left_text, component, locals) +
                        " + " +
                        as_concat_operand(*expr.operands[1], right, right_text, component, locals) +
                        ")",
                    {}};
            }
        }
        if (expr.op != "&&" && expr.op != "||" && char_pointer_text(*expr.operands[0]) &&
            char_pointer_text(*expr.operands[1])) {
            // Both sides are `const char*` in C++ (`(c ? "a" : "b") === "a"`), where the operator
            // would compare the addresses.
            left.text = "std::string_view(" + left.text + ")";
        }
        return ExprEmission{"(" + left.text + " " + expr.op + " " + right.text + ")", {}};
    }
    case ir::ExprKind::Unary: {
        if (expr.operands.size() != 1 || !expr.operands[0]) {
            return fail("a unary expression needs one operand");
        }
        if (expr.op != "!" && expr.op != "-" && expr.op != "+") {
            return fail("`" + expr.op + "` is not a compiled-tier unary operator");
        }
        ExprEmission value = emit_expr(*expr.operands[0], component, locals, records);
        if (!value.error.empty()) {
            return value;
        }
        return ExprEmission{"(" + expr.op + value.text + ")", {}};
    }
    default:
        break;
    case ir::ExprKind::ListFilter: {
        // ADR-066 item 3: `list.filter(item => <bool>)`. The generated C++ is a lambda over the
        // list, so the predicate's item name is a real local and the result is a new vector.
        if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
            return fail("a list filter needs a list and a predicate");
        }
        ExprEmission list = emit_expr(*expr.operands[0], component, locals, records);
        if (!list.error.empty()) {
            return list;
        }
        LocalBindings inner = locals;
        // The predicate's item name is a real C++ local, so it is bound for the predicate's
        // emission and shadows any outer name of the same spelling.
        const std::string element =
            list_element_ir_type(*expr.operands[0], component, records, locals);
        inner.push_back(LocalBinding{expr.id, expr.id, element.empty() ? "string" : element});
        ExprEmission predicate = emit_expr(*expr.operands[1], component, inner, records);
        if (!predicate.error.empty()) {
            return predicate;
        }
        // The predicate may read a generated member (`prop_query_`) or an enclosing loop's index
        // and item (`tessera_index`), so the lambda captures by reference: it runs immediately,
        // inside the full expression, so no reference outlives its referent.
        const std::string text = "tessera::ui::filter_list(" + list.text + ", [&](const auto& " +
                                 expr.id + ") { return " + predicate.text + "; })";
        return ExprEmission{text, {}};
    }
    case ir::ExprKind::ListSlice: {
        // ADR-066 item 3: `list.slice(start[, end])`. `slice_list` clamps the bounds, so the
        // generated code and the evaluator agree on an out-of-range bound.
        if (expr.operands.size() < 2 || expr.operands.size() > 3 || !expr.operands[0]) {
            return fail("a list slice needs a list and one or two bounds");
        }
        ExprEmission list = emit_expr(*expr.operands[0], component, locals, records);
        if (!list.error.empty()) {
            return list;
        }
        std::string text = "tessera::ui::slice_list(" + list.text;
        for (std::size_t i = 1; i < expr.operands.size(); ++i) {
            if (!expr.operands[i]) {
                return fail("a list slice bound is missing");
            }
            ExprEmission bound = emit_expr(*expr.operands[i], component, locals, records);
            if (!bound.error.empty()) {
                return bound;
            }
            text += ", " + bound.text;
        }
        text += ")";
        return ExprEmission{std::move(text), {}};
    }
    case ir::ExprKind::ListSort:
        return emit_list_sort(expr, component, locals, records);
    case ir::ExprKind::ListMap: // issue #1533, emit_list_sort.cpp
        return emit_list_map(expr, component, locals, records);
    case ir::ExprKind::ListReduce: // issue #1533, emit_list_sort.cpp
        return emit_list_reduce(expr, component, locals, records);
    case ir::ExprKind::ListFindIndex: // issue #1884, emit_list_sort.cpp
        return emit_list_find_index(expr, component, locals, records);
    case ir::ExprKind::ListIndex: // issue #1610 (ADR-134), emit_list_sort.cpp
        return emit_list_index(expr, component, locals, records);
    case ir::ExprKind::ListConcat:
        return emit_list_concat(expr, component, locals, records);
    case ir::ExprKind::Message:
        return emit_message(expr, component, locals, records);
    case ir::ExprKind::RecordUpdate: {
        // ADR-066 item 3: `{ ...record, field: value }`. The generated C++ copies the base and
        // assigns the written members, so the result keeps the record's member order.
        if (expr.id.empty()) {
            return fail("a record update needs a base reference");
        }
        ExprEmission base = emit_expr(*ir::make_ref(expr.id), component, locals, records);
        if (!base.error.empty()) {
            return base;
        }
        std::string text = "([&] { auto updated = " + base.text + ";";
        for (const ir::RecordField& field : expr.fields) {
            if (!field.value) {
                return fail("a record update field is missing its value");
            }
            ExprEmission value = emit_expr(*field.value, component, locals, records);
            if (!value.error.empty()) {
                return value;
            }
            text += " updated." + field.name + " = " + value.text + ";";
        }
        text += " return updated; }())";
        return ExprEmission{std::move(text), {}};
    }
    case ir::ExprKind::Template:
        return emit_template(expr, component, locals, records);
    case ir::ExprKind::Call:
        return emit_call_expr(expr, component, locals, records);
    case ir::ExprKind::Array:
        // An array literal is only a state/prop initial value (docs/specs/ir-v1.md section 4); the
        // initializer position has its own emitter so a braced list never leaks into an expression.
        return fail("an array literal has no C++ spelling in an expression position; it is only a "
                    "state or prop initial value");
    case ir::ExprKind::Record: {
        // ADR-051 section 5: a record value is designated aggregate initialization
        // (`Size{.w = 1, .h = 2}`), so the member names and their order are compiler-checked
        // against the generated struct. A record value only reaches an initializer position
        // (section 4.3).
        std::string text = expr.type + "{";
        bool first_field = true;
        for (std::size_t i = 0; i < expr.fields.size(); ++i) {
            const ir::RecordField& field = expr.fields[i];
            if (!field.value) {
                return fail("record `" + expr.type + "` field `" + field.name + "` has no value");
            }
            if (field.value->kind == ir::ExprKind::HandlerRef) {
                continue; // issue #1612: carrier assembly sets handler thunks separately
            }
            ExprEmission value = field.value->kind == ir::ExprKind::Array
                                     ? emit_initializer_expr(*field.value, component, records)
                                     : emit_expr(*field.value, component, locals, records);
            if (!value.error.empty()) {
                return value;
            }
            // A braced list does not convert to `std::optional<std::vector<T>>` (the optional's
            // converting constructor is explicit), so an optional list member names its vector
            // (ADR-103: `series: { data?: float[] }`).
            if (field.value->kind == ir::ExprKind::Array) {
                for (const ir::RecordType& record : records) {
                    if (record.name != expr.type) {
                        continue;
                    }
                    for (const ir::RecordMember& member : record.members) {
                        if (member.name == field.name && member.optional) {
                            if (const std::optional<std::string> held =
                                    cpp_type(member.type, records)) {
                                value.text = *held + value.text;
                            }
                        }
                    }
                }
            }
            // `std::optional<float>` constructs from a `double` literal through a converting
            // constructor, which MSVC reports as a narrowing conversion (C4244); spell the cast.
            if (field.value->kind != ir::ExprKind::Array) {
                for (const ir::RecordType& record : records) {
                    if (record.name != expr.type) {
                        continue;
                    }
                    for (const ir::RecordMember& member : record.members) {
                        if (member.name == field.name && member.optional) {
                            const std::optional<std::string> held = cpp_type(member.type, records);
                            if (held && *held == "float") {
                                value.text = "static_cast<float>(" + value.text + ")";
                            }
                        }
                    }
                }
            }
            if (!first_field) {
                text += ", ";
            }
            first_field = false;
            text += "." + field.name + " = " + value.text;
        }
        text += "}";
        return ExprEmission{std::move(text), {}};
    }
    case ir::ExprKind::HandlerRef:
        return fail("a handler reference is only valid as a context provider value");
    case ir::ExprKind::Lambda:
    case ir::ExprKind::Invoke:
    case ir::ExprKind::ComponentRef:
    case ir::ExprKind::Element:
        return fail("dynamic function, component and element values are interpreted tier only "
                    "(ADR-140)");
    }
    return emit_expr_tail(expr, component, locals, records);
}

} // namespace

} // namespace tessera::compiler::codegen::internal
