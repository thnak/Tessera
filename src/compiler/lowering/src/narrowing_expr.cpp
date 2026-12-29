// SPDX-License-Identifier: MIT

// Types, facts and the expression rewrite of the narrowing pass (narrowing.hpp).

#include "narrowing.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <algorithm>
#include <iterator>
#include <utility>
#include <variant>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kOptional = "optional<";
constexpr std::string_view kList = "list<";

bool is_optional(std::string_view type) {
    return type.starts_with(kOptional) && type.ends_with('>');
}

std::string unwrap(std::string_view type, std::string_view wrapper) {
    if (!type.starts_with(wrapper) || !type.ends_with('>')) {
        return std::string(type);
    }
    return std::string(type.substr(wrapper.size(), type.size() - wrapper.size() - 1));
}

bool is_null_literal(const ir::Expr& expr) {
    return expr.kind == ir::ExprKind::Literal && std::holds_alternative<ir::Null>(expr.literal);
}

bool is_comparison(std::string_view op) {
    return op == "==" || op == "!=" || op == "<" || op == "<=" || op == ">" || op == ">=";
}

bool is_logical(const ir::Expr& expr) {
    return expr.kind == ir::ExprKind::Binary && (expr.op == "&&" || expr.op == "||") &&
           expr.operands.size() == 2 && expr.operands[0] && expr.operands[1];
}

bool is_string(std::string_view type) {
    return type == "string" || type == "color";
}

bool is_number(std::string_view type) {
    return type == "int" || ir::is_floating_type(type) || type == "length";
}

// The zero value of a scalar type as a literal, or null when the type has none.
ir::ExprPtr zero_of(std::string_view type) {
    if (is_string(type)) {
        return ir::make_literal(std::string());
    }
    if (type == "int") {
        return ir::make_literal(std::int64_t{0});
    }
    if (is_number(type)) {
        return ir::make_literal(0.0);
    }
    if (type == "bool") {
        return ir::make_literal(false);
    }
    return nullptr;
}

// A copy of a reference or an `a?.b` chain; null for any other expression.
ir::ExprPtr copy_path(const ir::Expr& expr) {
    if (expr.kind == ir::ExprKind::Ref) {
        ir::ExprPtr out = ir::make_ref(expr.id);
        out->present = expr.present;
        return out;
    }
    if (expr.kind != ir::ExprKind::OptionalField || expr.operands.empty() || !expr.operands[0]) {
        return nullptr;
    }
    ir::ExprPtr base = copy_path(*expr.operands[0]);
    return base ? ir::make_optional_field(std::move(base), expr.id) : nullptr;
}

Facts united(Facts left, const Facts& right) {
    left.insert(right.begin(), right.end());
    return left;
}

Facts common(const Facts& left, const Facts& right) {
    Facts out;
    std::set_intersection(left.begin(), left.end(), right.begin(), right.end(),
                          std::inserter(out, out.end()));
    return out;
}

} // namespace

std::string Narrower::member_type(std::string_view record, std::string_view name) const {
    for (const ir::RecordType& type : records_) {
        if (type.name != record) {
            continue;
        }
        for (const ir::RecordMember& member : type.members) {
            if (member.name == name) {
                return member.optional && !is_optional(member.type)
                           ? std::string(kOptional) + member.type + ">"
                           : member.type;
            }
        }
    }
    return {};
}

std::string Narrower::path_type(std::string_view id) const {
    const std::size_t dot = id.find('.');
    const std::string_view base = id.substr(0, dot);
    std::string type;
    if (const auto local = locals.find(base); local != locals.end()) {
        type = local->second;
    } else if (base.starts_with("prop::")) {
        for (const ir::Prop& prop : component_.props) {
            if (base.substr(6) == prop.name) {
                type = prop.type;
            }
        }
    } else {
        for (const ir::State& state : component_.state) {
            if (state.id == base) {
                type = state.type;
            }
        }
        for (const ir::Environment& env : component_.environment) {
            if (env.id == base) {
                type = env.type;
            }
        }
    }
    std::string_view rest = dot == std::string_view::npos ? std::string_view{} : id.substr(dot + 1);
    while (!rest.empty() && !type.empty()) {
        const std::size_t next = rest.find('.');
        type = member_type(unwrap(type, kOptional), rest.substr(0, next));
        rest = next == std::string_view::npos ? std::string_view{} : rest.substr(next + 1);
    }
    return type;
}

std::string Narrower::type_of(const ir::Expr& expr) const {
    switch (expr.kind) {
    case ir::ExprKind::Literal:
        if (std::holds_alternative<bool>(expr.literal)) {
            return "bool";
        }
        if (std::holds_alternative<std::int64_t>(expr.literal)) {
            return "int";
        }
        if (std::holds_alternative<double>(expr.literal)) {
            return "double";
        }
        return std::holds_alternative<std::string>(expr.literal) ? "string" : "";
    case ir::ExprKind::Ref:
        return path_type(expr.id);
    case ir::ExprKind::OptionalField: {
        if (expr.operands.size() != 1 || !expr.operands[0]) {
            return {};
        }
        const std::string base = unwrap(type_of(*expr.operands[0]), kOptional);
        const std::string field = member_type(base, expr.id);
        return field.empty() || is_optional(field) ? field : std::string(kOptional) + field + ">";
    }
    case ir::ExprKind::Coalesce:
        return expr.operands.size() == 2 && expr.operands[1] ? type_of(*expr.operands[1]) : "";
    case ir::ExprKind::Unary:
        if (expr.op == "!") {
            return "bool";
        }
        return expr.operands.size() == 1 && expr.operands[0] ? type_of(*expr.operands[0]) : "";
    case ir::ExprKind::Binary:
        if (is_comparison(expr.op)) {
            return "bool";
        }
        if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
            return {};
        }
        if (is_logical(expr)) {
            // `a && b` is a bool only when the value side is one.
            return type_of(*expr.operands[1]) == "bool" ? "bool" : "";
        }
        if (is_string(type_of(*expr.operands[0])) || is_string(type_of(*expr.operands[1]))) {
            return "string";
        }
        return type_of(*expr.operands[0]);
    case ir::ExprKind::Conditional:
        return expr.operands.size() == 3 && expr.operands[1] ? type_of(*expr.operands[1]) : "";
    case ir::ExprKind::Template:
    case ir::ExprKind::Message:
        return "string";
    default:
        return {};
    }
}

std::vector<std::string> Narrower::prefixes(const ir::Expr& expr) const {
    std::vector<std::string> out;
    if (expr.kind == ir::ExprKind::Ref) {
        for (std::size_t dot = expr.id.find('.'); dot != std::string::npos;
             dot = expr.id.find('.', dot + 1)) {
            out.push_back(expr.id.substr(0, dot));
        }
        out.push_back(expr.id);
    } else if (expr.kind == ir::ExprKind::OptionalField && expr.operands.size() == 1 &&
               expr.operands[0]) {
        out = prefixes(*expr.operands[0]);
        if (!out.empty()) {
            out.push_back(out.back() + "." + expr.id);
        }
    }
    return out;
}

// What is known to hold a value when `expr` is truthy (`when`) or falsy.
Facts Narrower::holds(const ir::Expr& expr, bool when) const {
    const auto path = [this](const ir::Expr& value) {
        const std::vector<std::string> all = prefixes(value);
        return Facts(all.begin(), all.end());
    };
    if (expr.kind == ir::ExprKind::Unary && expr.op == "!" && expr.operands.size() == 1 &&
        expr.operands[0]) {
        return holds(*expr.operands[0], !when);
    }
    if (is_logical(expr)) {
        const Facts left = holds(*expr.operands[0], when);
        // Both sides of a truthy `&&` (or a falsy `||`) held; otherwise either one decided.
        if (when == (expr.op == "&&")) {
            return united(left, holds(*expr.operands[1], when));
        }
        // The other side decided only after the first one did not: `a && b` is falsy when `a`
        // is, or when `a` is truthy and `b` is falsy.
        return common(left,
                      united(holds(*expr.operands[0], !when), holds(*expr.operands[1], when)));
    }
    if (expr.kind == ir::ExprKind::Binary && (expr.op == "==" || expr.op == "!=") &&
        expr.operands.size() == 2 && expr.operands[0] && expr.operands[1]) {
        for (std::size_t side = 0; side < 2; ++side) {
            const ir::Expr& value = *expr.operands[side];
            const ir::Expr& other = *expr.operands[1 - side];
            if (is_null_literal(other)) {
                return when == (expr.op == "!=") ? path(value) : Facts{};
            }
            // Equal to a literal that is not null: the value is there.
            if (other.kind == ir::ExprKind::Literal && when == (expr.op == "==")) {
                return path(value);
            }
        }
        return {};
    }
    return when ? path(expr) : Facts{};
}

Facts Narrower::assume(const ir::Expr& expr, const Facts& facts, bool when) const {
    return united(facts, holds(expr, when));
}

// Bit `i` of the mask is set when the first `i + 1` segments of `id` name an optional that
// `facts` proves present.
std::uint32_t Narrower::mask_of(std::string_view id, const Facts& facts) const {
    std::uint32_t mask = 0;
    std::uint32_t bit = 1;
    for (std::size_t end = id.find('.'); bit != 0; end = id.find('.', end + 1), bit <<= 1U) {
        const std::string_view prefix = id.substr(0, end);
        if (facts.contains(prefix) && is_optional(path_type(prefix))) {
            mask |= bit;
        }
        if (end == std::string_view::npos) {
            break;
        }
    }
    return mask;
}

bool Narrower::tests_nullable(const ir::Expr& expr) const {
    if (expr.kind == ir::ExprKind::Unary && expr.op == "!" && expr.operands.size() == 1 &&
        expr.operands[0]) {
        return tests_nullable(*expr.operands[0]);
    }
    if (is_logical(expr)) {
        return tests_nullable(*expr.operands[0]) || tests_nullable(*expr.operands[1]);
    }
    if (expr.kind == ir::ExprKind::Binary && (expr.op == "==" || expr.op == "!=") &&
        expr.operands.size() == 2 && expr.operands[0] && expr.operands[1]) {
        return is_null_literal(*expr.operands[0]) || is_null_literal(*expr.operands[1]);
    }
    return is_optional(type_of(expr));
}

void Narrower::rewrite(ir::ExprPtr& expr, const Facts& facts, Position position) {
    if (!expr) {
        return;
    }
    if (is_logical(*expr)) {
        rewrite_logical(expr, facts, position);
        return;
    }
    const std::string type = position == Position::Condition ? type_of(*expr) : std::string();
    if (!is_optional(type)) {
        rewrite(*expr, facts, position);
        return;
    }
    // A nullable value as a condition. A record or a list is truthy when present; a string or a
    // number also has to be non-empty or non-zero, as in JavaScript.
    rewrite_optional(*expr, facts);
    const std::string inner = unwrap(type, kOptional);
    if (ir::ExprPtr zero = zero_of(inner)) {
        ir::ExprPtr value = ir::make_coalesce(std::move(expr), std::move(zero));
        expr = inner == "bool" ? std::move(value)
                               : ir::make_binary("!=", std::move(value), zero_of(inner));
    } else {
        expr = ir::make_binary("!=", std::move(expr), ir::make_literal(ir::Null{}));
    }
}

void Narrower::rewrite_logical(ir::ExprPtr& expr, const Facts& facts, Position position) {
    ir::ExprPtr& left = expr->operands[0];
    ir::ExprPtr& right = expr->operands[1];
    const bool both = expr->op == "&&";
    const Facts inner = assume(*left, facts, both);
    const std::string right_type = type_of(*right);
    if (position == Position::Condition || right_type == "bool") {
        rewrite(left, facts, Position::Condition);
        rewrite(right, inner, Position::Condition);
        return;
    }
    // `user && user.name`: the value side or nothing. A number renders only in a text position.
    const bool renders =
        is_string(right_type) || (position == Position::Text && is_number(right_type));
    if (both && renders && tests_nullable(*left)) {
        rewrite(left, facts, Position::Condition);
        rewrite(right, inner, position);
        expr = ir::make_conditional(std::move(left), std::move(right),
                                    ir::make_literal(std::string()));
        return;
    }
    // `name || "anon"` over a nullable scalar: the value when truthy, else the other side.
    const std::string left_type = type_of(*left);
    if (!both && is_optional(left_type) && unwrap(left_type, kOptional) == right_type &&
        (is_string(right_type) || is_number(right_type))) {
        rewrite_optional(*left, facts);
        ir::ExprPtr copy = copy_path(*left);
        if (!copy) {
            rewrite(right, facts, Position::Value);
            return;
        }
        copy = ir::make_coalesce(std::move(copy), zero_of(right_type));
        ir::ExprPtr test = ir::make_binary(
            "!=", ir::make_coalesce(std::move(left), zero_of(right_type)), zero_of(right_type));
        rewrite(right, facts, position);
        expr = ir::make_conditional(std::move(test), std::move(copy), std::move(right));
        return;
    }
    // Any other shape has no value form; nothing is narrowed, so codegen still names a read
    // that would need it.
    rewrite(left, facts, Position::Value);
    rewrite(right, facts, Position::Value);
}

void Narrower::rewrite_optional(ir::Expr& expr, const Facts& facts) {
    if (expr.kind == ir::ExprKind::Ref) {
        Facts way = facts;
        if (const auto own = way.find(expr.id); own != way.end()) {
            way.erase(own);
        }
        expr.present = mask_of(expr.id, way);
        return;
    }
    if (expr.kind == ir::ExprKind::OptionalField && !expr.operands.empty() && expr.operands[0]) {
        rewrite_optional(*expr.operands[0], facts);
        return;
    }
    rewrite(expr, facts, Position::Value);
}

void Narrower::rewrite(ir::Expr& expr, const Facts& facts, Position position) {
    const Position nested = position == Position::Condition ? Position::Value : position;
    switch (expr.kind) {
    case ir::ExprKind::Ref:
        expr.present = mask_of(expr.id, facts);
        return;
    case ir::ExprKind::OptionalField:
    case ir::ExprKind::Coalesce:
        if (!expr.operands.empty() && expr.operands[0]) {
            rewrite_optional(*expr.operands[0], facts);
        }
        if (expr.operands.size() > 1) {
            rewrite(expr.operands[1], facts, nested);
        }
        return;
    case ir::ExprKind::Unary:
        for (ir::ExprPtr& operand : expr.operands) {
            rewrite(operand, facts, expr.op == "!" ? Position::Condition : Position::Value);
        }
        return;
    case ir::ExprKind::Binary: {
        if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
            return;
        }
        const bool equality = expr.op == "==" || expr.op == "!=";
        for (std::size_t side = 0; side < 2; ++side) {
            if (equality && is_null_literal(*expr.operands[1 - side])) {
                rewrite_optional(*expr.operands[side], facts);
            } else {
                rewrite(expr.operands[side], facts, Position::Value);
            }
        }
        return;
    }
    case ir::ExprKind::Conditional: {
        if (expr.operands.size() != 3 || !expr.operands[0] || !expr.operands[1] ||
            !expr.operands[2]) {
            return;
        }
        const Facts then_facts = assume(*expr.operands[0], facts, true);
        const Facts else_facts = assume(*expr.operands[0], facts, false);
        rewrite(expr.operands[0], facts, Position::Condition);
        rewrite(expr.operands[1], then_facts, position);
        rewrite(expr.operands[2], else_facts, position);
        return;
    }
    case ir::ExprKind::Template:
        for (ir::TemplatePart& part : expr.parts) {
            rewrite(part.expr, facts, Position::Text);
        }
        return;
    case ir::ExprKind::ListFilter:
    case ir::ExprKind::ListFindIndex:
    case ir::ExprKind::ListSort:
    case ir::ExprKind::ListMap:
    case ir::ExprKind::ListReduce: {
        if (expr.operands.empty() || !expr.operands[0]) {
            return;
        }
        rewrite(expr.operands[0], facts, Position::Value);
        const std::string element = unwrap(type_of(*expr.operands[0]), kList);
        const LocalTypes outer = locals;
        const bool reduce = expr.kind == ir::ExprKind::ListReduce;
        // The names the operation binds shadow any outer fact about the same spelling.
        Facts inner = facts;
        for (const std::string* name : {&expr.id, &expr.id2}) {
            if (!name->empty()) {
                inner.erase(*name);
                locals[*name] = reduce && name == &expr.id ? "" : element;
            }
        }
        const bool predicate = expr.kind == ir::ExprKind::ListFilter ||
                               expr.kind == ir::ExprKind::ListFindIndex ||
                               (expr.kind == ir::ExprKind::ListSort && expr.op == "less");
        for (std::size_t i = 1; i < expr.operands.size(); ++i) {
            rewrite(expr.operands[i], inner, predicate ? Position::Condition : Position::Value);
        }
        locals = outer;
        return;
    }
    case ir::ExprKind::RecordUpdate:
        expr.present = mask_of(expr.id, facts);
        break;
    default:
        break;
    }
    for (ir::ExprPtr& operand : expr.operands) {
        rewrite(operand, facts, Position::Value);
    }
    for (ir::RecordField& field : expr.fields) {
        rewrite(field.value, facts, Position::Value);
    }
}

} // namespace tessera::compiler::lowering::internal
