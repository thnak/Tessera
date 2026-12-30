// SPDX-License-Identifier: MIT

// Entry point and operator dispatch for expression lowering (docs/design/jsx-ir-lowering.md
// section 9, slice 5; docs/specs/jsx-subset-v1.md section 8.2).

#include "expression_lowering_internal.hpp"
#include "hook_lowering_internal.hpp"
#include "tessera/compiler/jsx/parser.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kUnsupported = "TESSERA_IR_UNSUPPORTED";
constexpr std::string_view kMalformed = "TESSERA_IR_MALFORMED";

bool is_ir_binary_op(std::string_view op) {
    constexpr std::string_view kOps[] = {"+", "-", "*", "/", "%", "<", "<=", ">", ">=", "&&", "||"};
    for (const std::string_view candidate : kOps) {
        if (candidate == op) {
            return true;
        }
    }
    return false;
}

bool is_ir_unary_op(std::string_view op) {
    return op == "!" || op == "-" || op == "+" || op == "typeof";
}

// `===` and `!==` are the only equality the parser lets through (loose `==`/`!=` is rejected at
// parse time, docs/specs/jsx-subset-v1.md section 8.2); the IR has no implicit conversions, so
// they become `==`/`!=`. A hand-built AST with a loose operator is rejected instead of mapped.
bool map_binary_op(std::string_view source, std::string& ir_op) {
    if (source == "===") {
        ir_op = "==";
        return true;
    }
    if (source == "!==") {
        ir_op = "!=";
        return true;
    }
    if (is_ir_binary_op(source)) {
        ir_op = std::string(source);
        return true;
    }
    return false;
}

bool check_operands(LoweringState& state, const jsx::Expr& expr, std::size_t count,
                    std::string_view what) {
    if (expr.operands.size() != count) {
        fail(state, kMalformed,
             std::string(what) + " needs " + std::to_string(count) + " operand(s)", expr.span);
        return false;
    }
    for (const jsx::ExprPtr& operand : expr.operands) {
        if (!operand) {
            fail(state, kMalformed, std::string(what) + " has a missing operand", expr.span);
            return false;
        }
    }
    return true;
}

ir::ExprPtr lower_conditional(LoweringState& state, const jsx::Expr& expr) {
    if (!check_operands(state, expr, 3, "a conditional")) {
        return nullptr;
    }
    ir::ExprPtr test = lower_expr(state, *expr.operands[0]);
    if (!test) {
        return nullptr;
    }
    ir::ExprPtr then_value = lower_expr(state, *expr.operands[1]);
    if (!then_value) {
        return nullptr;
    }
    ir::ExprPtr else_value = lower_expr(state, *expr.operands[2]);
    if (!else_value) {
        return nullptr;
    }
    return ir::make_conditional(std::move(test), std::move(then_value), std::move(else_value));
}

ir::ExprPtr lower_unary(LoweringState& state, const jsx::Expr& expr) {
    if (!check_operands(state, expr, 1, "a unary expression")) {
        return nullptr;
    }
    if (!is_ir_unary_op(expr.text)) {
        fail(state, kUnsupported,
             "unsupported unary operator `" + expr.text +
                 "`; ir-v1.md section 4 allows `!`, `-` and `+`, and `typeof` in the interpreted "
                 "tier",
             expr.span);
        return nullptr;
    }
    // ADR-140 section 2 (#1796): `typeof` is a dynamic feature of the interpreted tier.
    if (expr.text == "typeof" && state.context.tier != jsx::Tier::Interpreted) {
        fail(state, kUnsupported, "`typeof` is a dynamic feature and is interpreted tier only",
             expr.span, "compile the unit for the interpreted tier (ADR-140)");
        return nullptr;
    }
    // `-2147483648` is the one integer spelling that only exists after the minus sign: the
    // positive value does not fit int32, but the negated one is the minimum int that ir-v1.md
    // section 4.1 defines. Fold exactly that case so the minimum int is expressible; any other
    // literal keeps its unary node (this is not general constant folding).
    if (expr.text == "-") {
        const jsx::Expr& operand = *expr.operands[0];
        if (operand.kind == jsx::ExprKind::Number && !has_fraction_or_exponent(operand.text) &&
            std::isfinite(operand.number) && !int32_value(operand.number)) {
            if (const std::optional<std::int64_t> negated = int32_value(-operand.number)) {
                return ir::make_literal(*negated);
            }
        }
    }
    ir::ExprPtr value = lower_expr(state, *expr.operands[0]);
    if (!value) {
        return nullptr;
    }
    return ir::make_unary(expr.text, std::move(value));
}

ir::ExprPtr lower_binary(LoweringState& state, const jsx::Expr& expr) {
    if (!check_operands(state, expr, 2, "a binary expression")) {
        return nullptr;
    }
    // Issue #1884: `key in map` is map membership, the `mapHas(map, key)` call (the source order
    // of the operands is reversed, so the map is the receiver).
    if (expr.text == "in") {
        ir::ExprPtr key = lower_expr(state, *expr.operands[0]);
        if (!key) {
            return nullptr;
        }
        ir::ExprPtr map = lower_expr(state, *expr.operands[1]);
        if (!map) {
            return nullptr;
        }
        std::vector<ir::ExprPtr> args;
        args.push_back(std::move(map));
        args.push_back(std::move(key));
        return ir::make_call("mapHas", std::move(args));
    }
    // ADR-066 item 1: `a ?? b` over an `optional<T>` is its own IR kind, not a binary operator,
    // because the IR has no null literal to compare against. The type rule (the left side must be
    // an optional) is the validator's job; the lowering only has to produce the node.
    if (expr.text == "??") {
        // Issue #1610 (ADR-134): `list[i] ?? d` is the index read with `d` as its fallback.
        std::string path;
        if (index_read_base(*expr.operands[0], path) != nullptr) {
            return lower_index_read(state, *expr.operands[0], expr.operands[1].get());
        }
        ir::ExprPtr value = lower_expr(state, *expr.operands[0]);
        if (!value) {
            return nullptr;
        }
        ir::ExprPtr fallback = lower_expr(state, *expr.operands[1]);
        if (!fallback) {
            return nullptr;
        }
        return ir::make_coalesce(std::move(value), std::move(fallback));
    }
    const auto is_nullish = [](const jsx::Expr& operand) {
        return operand.kind == jsx::ExprKind::Null ||
               (operand.kind == jsx::ExprKind::Identifier && operand.text == "undefined");
    };
    // The parser lets `== null` and `!= null` through: over a nullable value they are the strict
    // forms (jsx-subset-v1.md section 8.2).
    const bool equality =
        expr.text == "===" || expr.text == "!==" || expr.text == "==" || expr.text == "!=";
    const bool nullish =
        equality && (is_nullish(*expr.operands[0]) || is_nullish(*expr.operands[1]));
    std::string source = expr.text;
    if (nullish && source.size() == 2) {
        source += '=';
    }
    std::string op;
    if (!map_binary_op(source, op)) {
        const std::string suggestion = expr.text == "==" || expr.text == "!="
                                           ? "use `===` or `!==`"
                                           : "ir-v1.md section 4 lists the supported operators";
        fail(state, kUnsupported, "unsupported binary operator `" + expr.text + "`", expr.span,
             suggestion);
        return nullptr;
    }
    const auto lower_operand = [&](const jsx::Expr& operand) {
        return nullish && is_nullish(operand) ? ir::make_literal(ir::Null{})
                                              : lower_expr(state, operand);
    };
    ir::ExprPtr left = lower_operand(*expr.operands[0]);
    if (!left) {
        return nullptr;
    }
    ir::ExprPtr right = lower_operand(*expr.operands[1]);
    if (!right) {
        return nullptr;
    }
    return ir::make_binary(op, std::move(left), std::move(right));
}

// `a?.b` over a base that is declared non-optional is the plain field. An omittable prop of a
// non-optional type is refused: it would read the default value where JavaScript reads undefined.
ir::ExprPtr lower_optional_field(LoweringState& state, const jsx::Expr& expr, ir::ExprPtr base) {
    const NameResolver* names = resolver_of(state);
    if (names != nullptr && base->kind == ir::ExprKind::Ref) {
        const std::string chain = reference_chain(*expr.operands[0]);
        const std::optional<std::string> type = names->declared_type(chain);
        if (type && !type->starts_with("optional<")) {
            const std::string_view id = base->id;
            if (id.starts_with("prop::") && names->absent_marker(id.substr(6))) {
                fail(state, kUnsupported,
                     "`" + chain + "?." + expr.text + "` reads an omittable prop of type `" +
                         *type + "`, which cannot tell an omitted value from a default one",
                     expr.span, "declare the prop `" + chain + "?: " + *type + " | null`");
                return nullptr;
            }
            return ir::make_ref(base->id + "." + expr.text);
        }
    }
    return ir::make_optional_field(std::move(base), expr.text);
}

} // namespace

ir::ExprPtr lower_expr_inner(LoweringState& state, const jsx::Expr& expr) {
    switch (expr.kind) {
    case jsx::ExprKind::Number:
    case jsx::ExprKind::String:
    case jsx::ExprKind::Boolean:
    case jsx::ExprKind::Null:
        return lower_literal(state, expr);
    case jsx::ExprKind::Identifier:
    case jsx::ExprKind::Member:
        return lower_reference(state, expr);
    case jsx::ExprKind::OptionalMember: {
        // ADR-066 item 1: `a?.b` over an `optional<T>`. The base is lowered like any expression and
        // the field is kept by name; the validator checks that the base is an optional.
        // ADR-140 section 3.3 (#1798): `a?.[k]` in the interpreted tier is the null-safe total
        // `indexGet`.
        if (expr.text == "[]" && expr.operands.size() == 2 && expr.operands[0] &&
            expr.operands[1]) {
            if (state.context.tier != jsx::Tier::Interpreted) {
                fail(state, kUnsupported, "optional index access is interpreted tier only",
                     expr.span, "compile the unit for the interpreted tier (ADR-140)");
                return nullptr;
            }
            ir::ExprPtr base = lower_expr(state, *expr.operands[0]);
            ir::ExprPtr key = base ? lower_expr(state, *expr.operands[1]) : nullptr;
            if (!key) {
                return nullptr;
            }
            std::vector<ir::ExprPtr> args;
            args.push_back(std::move(base));
            args.push_back(std::move(key));
            return ir::make_call("indexGet", std::move(args));
        }
        if (expr.operands.size() != 1 || !expr.operands[0]) {
            fail(state, kMalformed, "an optional field access needs one operand", expr.span);
            return nullptr;
        }
        // Issue #1610: `list[i]?.member` reads the member, total like `list[i].member`.
        if (std::string path; index_read_base(expr, path) != nullptr) {
            return lower_index_read(state, expr, nullptr);
        }
        ir::ExprPtr base = lower_expr(state, *expr.operands[0]);
        if (!base) {
            return nullptr;
        }
        return lower_optional_field(state, expr, std::move(base));
    }
    case jsx::ExprKind::Unary:
        return lower_unary(state, expr);
    case jsx::ExprKind::Binary:
        return lower_binary(state, expr);
    case jsx::ExprKind::Conditional:
        return lower_conditional(state, expr);
    case jsx::ExprKind::Template:
        return lower_template(state, expr);
    case jsx::ExprKind::Call:
        return lower_call(state, expr);
    case jsx::ExprKind::Regex:
        fail(state, kUnsupported,
             "a regular expression literal is only supported as `/pattern/.test(text)`", expr.span,
             "write `/pattern/.test(value)`");
        return nullptr;
    case jsx::ExprKind::Array: {
        // `[...]` is an IR `array` expression (docs/specs/ir-v1.md section 4). The subset spec
        // (8.4) only allows it as a `useState` initial of a declared `T[]` type, a list-loop source
        // or a top-level constant; lowering an array literal here keeps the IR faithful, and the
        // use sites enforce their own rules (the hook pass requires literal elements).
        std::vector<ir::ExprPtr> elements;
        elements.reserve(expr.operands.size());
        // ADR-111 item 3: with a spread the array is one `listConcat`: each spread is a part, and
        // each run of plain elements is a one-element-or-more `array` part.
        std::vector<ir::ExprPtr> parts;
        const auto flush = [&] {
            if (!elements.empty()) {
                parts.push_back(ir::make_array(std::move(elements)));
                elements.clear();
            }
        };
        bool spread = false;
        for (const jsx::ExprPtr& element : expr.operands) {
            if (!element) {
                fail(state, kMalformed, "an array literal has a missing element", expr.span);
                return nullptr;
            }
            if (element->kind == jsx::ExprKind::Spread) {
                if (element->operands.size() != 1 || !element->operands[0] ||
                    element->operands[0]->kind == jsx::ExprKind::Array) {
                    fail(state, kUnsupported,
                         "a spread source is a list reference or a `filter`/`slice`/spread of one",
                         element->span, "write `[...items, value]`");
                    return nullptr;
                }
                ir::ExprPtr source = lower_expr(state, *element->operands[0]);
                if (!source) {
                    return nullptr;
                }
                flush();
                parts.push_back(std::move(source));
                spread = true;
                continue;
            }
            if (element->kind == jsx::ExprKind::Array) {
                fail(
                    state, kUnsupported,
                    "a nested array literal has no IR form; `list<list<T>>` is not supported in v1",
                    element->span);
                return nullptr;
            }
            ir::ExprPtr lowered = lower_expr(state, *element);
            if (!lowered) {
                return nullptr;
            }
            elements.push_back(std::move(lowered));
        }
        if (spread) {
            flush();
            // `[...a]` is the list itself.
            return parts.size() == 1 ? std::move(parts.front())
                                     : ir::make_list_concat(std::move(parts));
        }
        return ir::make_array(std::move(elements));
    }
    case jsx::ExprKind::Object:
        // ADR-140 section 3.3 (#1798): a plain object literal is an interpreted-tier value
        // (a JSON object built with objectOf/objectMerge); the compiled tier keeps the map form.
        if (state.context.tier == jsx::Tier::Interpreted) {
            return lower_stdlib_object(state, expr);
        }
        if (is_map_object(expr)) {
            return lower_map_object(state, expr);
        }
        fail(state, kUnsupported,
             "an object literal is not an IR expression; V1 accepts one only as a `style` or "
             "`props` value (jsx-subset-v1.md sections 8.5 and 10.3)",
             expr.span);
        return nullptr;
    case jsx::ExprKind::Arrow:
        // ADR-140 section 3.1 (#1797): arrows and function expressions are first-class function
        // values in the interpreted tier; the compiled tier reports the tier diagnostic.
        if (state.context.tier != jsx::Tier::Interpreted) {
            fail(state, "TESSERA_JSX_SUBSET_FUNCTION_VALUE",
                 "a function value is a dynamic feature and is interpreted tier only", expr.span,
                 "compile the unit for the interpreted tier (ADR-140), or declare a handler");
            return nullptr;
        }
        return lower_function_value(state, expr);
    case jsx::ExprKind::Jsx:
        // ADR-140 section 3.1/3.2 (#1797): a JSX element as a value (a render prop result or a
        // function component body); the compiled tier reports the tier diagnostic.
        return lower_jsx_expression(state, expr);
    case jsx::ExprKind::Spread:
        fail(state, kUnsupported, "a spread is only valid inside an array literal", expr.span,
             "write `[...items, value]`");
        return nullptr;
    case jsx::ExprKind::Return:
        fail(state, kMalformed, "`return` is only valid inside an arrow body", expr.span);
        return nullptr;
    // ADR-066 item 2: the handler-body statement forms are lowered by `handler_control.cpp`, which
    // walks a handler body. They are not expressions, so reaching one here means the statement was
    // written where a value is expected.
    case jsx::ExprKind::If:
    case jsx::ExprKind::Block:
    case jsx::ExprKind::Const:
    case jsx::ExprKind::Switch:
    case jsx::ExprKind::Try:
    case jsx::ExprKind::Loop: // the script dialect's only (mock files): the grammar never builds it
    case jsx::ExprKind::BreakContinue:
    case jsx::ExprKind::ForOf:
    case jsx::ExprKind::AsyncFunction:
        fail(state, kUnsupported,
             "`if`, a block, `const`, `for...of` and `switch` are handler statements, not "
             "expressions; they are "
             "only valid inside a handler body (jsx-subset-v1.md section 9.2)",
             expr.span);
        return nullptr;
    }
    fail(state, kUnsupported, "the expression kind has no IR form", expr.span);
    return nullptr;
}

// ADR-140 section 2 (#1796): whether an `as T` assertion is a checked cast (a declared type, a
// tuple, an inline object or `unknown`) rather than the common subset's no-op primitive assertion.
bool is_checked_cast_target(const jsx::TypeNode& type, const ExpressionLoweringContext& context) {
    switch (type.kind) {
    case jsx::TypeKind::Tuple:
        return true;
    case jsx::TypeKind::Name: {
        if (!type.children.empty() || type.text.empty()) {
            return false;
        }
        if (type.text == "unknown") {
            return true;
        }
        if (context.declared_types == nullptr) {
            return false;
        }
        for (const std::string& name : *context.declared_types) {
            if (name == type.text) {
                return true;
            }
        }
        return false;
    }
    default:
        return false;
    }
}

ir::ExprPtr lower_expr(LoweringState& state, const jsx::Expr& expr) {
    ir::ExprPtr lowered = lower_expr_inner(state, expr);
    for (const jsx::HelperBoundary& boundary : expr.boundaries) {
        if (lowered) {
            lowered = cross_helper_boundary(state, std::move(lowered), boundary, expr.span);
        }
    }
    if (!lowered || !expr.cast_type || state.context.tier != jsx::Tier::Interpreted ||
        !is_checked_cast_target(*expr.cast_type, state.context)) {
        return lowered;
    }
    const std::optional<std::string> target = lower_written_type(*expr.cast_type);
    if (!target) {
        fail(state, kUnsupported,
             "the checked cast target `" + jsx::dump(*expr.cast_type) + "` has no IR form in v1",
             expr.span, "cast to a declared record or a tuple type");
        return nullptr;
    }
    return ir::make_check_cast(*target, std::move(lowered));
}

} // namespace tessera::compiler::lowering::internal

namespace tessera::compiler::lowering {

ExpressionLoweringResult lower_expression(const jsx::Expr& expr,
                                          const ExpressionLoweringContext& context) {
    internal::LoweringState state{context, std::nullopt, {}, {}, {}, nullptr, {}, nullptr};
    state.node_state = static_cast<internal::NodeState*>(context.node_state);
    ir::ExprPtr lowered = internal::lower_expr(state, expr);
    if (!lowered && !state.error) {
        // Defensive: every branch above reports before returning null.
        internal::fail(state, "TESSERA_IR_MALFORMED", "the expression produced no IR", expr.span);
    }
    if (state.error) {
        ExpressionLoweringErrors errors;
        errors.push_back(std::move(*state.error));
        return std::unexpected(std::move(errors));
    }
    return lowered;
}

} // namespace tessera::compiler::lowering
