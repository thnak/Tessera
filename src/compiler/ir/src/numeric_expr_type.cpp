// SPDX-License-Identifier: MIT

#include "tessera/compiler/ir/numeric_expr_type.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <cstdint>
#include <optional>
#include <string_view>
#include <variant>

namespace tessera::compiler::ir {

namespace {

// A type with a flag: `weak` means it came from literals only (lenient mode).
struct Ty {
    std::string name;
    bool weak = false;
    [[nodiscard]] bool known() const {
        return !name.empty();
    }
};

using Resolver = std::function<std::string(const Expr&)>;

std::optional<NumericType> numeric(std::string_view name) {
    return find_numeric_type(name);
}

// bool is an int in arithmetic.
std::string arithmetic_name(const std::string& name) {
    return name == "bool" ? std::string("int") : name;
}

std::string declared_to_type(const std::string& declared) {
    if (declared == "bool" || numeric(declared)) {
        return declared;
    }
    return {};
}

bool is_signed_32(const NumericType& type) {
    return type.kind == NumericKind::Signed && type.bits == 32;
}

// The name a result of an integer type carries: any 32 bit signed type is `int`.
std::string result_name(const NumericType& type) {
    return is_signed_32(type) ? std::string("int") : std::string(type.name);
}

NumericType promote(NumericType type) {
    if (is_integral(type) && type.bits < 32) {
        return *numeric("int");
    }
    return type;
}

Ty make(std::string name, bool weak = false) {
    return Ty{std::move(name), weak};
}

Ty literal_type(const Expr& expr) {
    if (std::holds_alternative<bool>(expr.literal)) {
        return make("bool");
    }
    if (const auto* integer = std::get_if<std::int64_t>(&expr.literal)) {
        const bool fits = integer_literal_fits(*numeric("int"), *integer);
        return make(fits ? "int" : "int64_t", true);
    }
    if (std::holds_alternative<double>(expr.literal)) {
        return make("double", true);
    }
    return {};
}

class Inference {
public:
    Inference(const Resolver& resolver, bool lenient)
        : resolver_(resolver),
          lenient_(lenient) {}

    Ty infer(const Expr& expr) const {
        switch (expr.kind) {
        case ExprKind::Literal:
            return literal_type(expr);
        case ExprKind::Ref:
        case ExprKind::ListIndex:
            return make(declared_to_type(resolver_ ? resolver_(expr) : std::string{}));
        case ExprKind::Binary:
            return binary(expr);
        case ExprKind::Unary:
            return unary(expr);
        case ExprKind::Conditional:
            return expr.operands.size() == 3 && expr.operands[1] && expr.operands[2]
                       ? join(infer(*expr.operands[1]), infer(*expr.operands[2]))
                       : Ty{};
        case ExprKind::Coalesce:
            return coalesce(expr);
        case ExprKind::Call:
            return call(expr);
        default:
            return {};
        }
    }

private:
    // The usual arithmetic conversions, with the literal adaptation of lenient mode.
    Ty join(const Ty& left, const Ty& right) const {
        if (!left.known() || !right.known()) {
            return {};
        }
        if (lenient_ && left.weak != right.weak) {
            const Ty& weak = left.weak ? left : right;
            const Ty& strong = left.weak ? right : left;
            const auto strong_type = numeric(arithmetic_name(strong.name));
            if (weak.name == "double" && strong_type && !is_integral(*strong_type)) {
                return make(std::string(strong_type->name));
            }
        }
        const std::string name = common_numeric_type(left.name, right.name);
        return name.empty() ? Ty{} : make(name, left.weak && right.weak);
    }

    Ty binary(const Expr& expr) const {
        if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
            return {};
        }
        const std::string_view op = expr.op;
        if (op == "<" || op == "<=" || op == ">" || op == ">=" || op == "==" || op == "!=" ||
            op == "===" || op == "!==" || op == "&&" || op == "||") {
            return make("bool");
        }
        if (op == "+" || op == "-" || op == "*" || op == "/" || op == "%") {
            return join(infer(*expr.operands[0]), infer(*expr.operands[1]));
        }
        return {};
    }

    Ty unary(const Expr& expr) const {
        if (expr.operands.size() != 1 || !expr.operands[0]) {
            return {};
        }
        if (expr.op == "!") {
            return make("bool");
        }
        if (expr.op != "-" && expr.op != "+") {
            return {};
        }
        const Ty value = infer(*expr.operands[0]);
        const auto type = value.known() ? numeric(arithmetic_name(value.name)) : std::nullopt;
        return type ? make(result_name(promote(*type)), value.weak) : Ty{};
    }

    Ty coalesce(const Expr& expr) const {
        if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
            return {};
        }
        // The first operand is an `optional<T>` ref: the resolver reports the declared type with
        // its wrapper, so strip it here.
        const Expr& first = *expr.operands[0];
        if (first.kind != ExprKind::Ref && first.kind != ExprKind::ListIndex) {
            return {};
        }
        std::string declared = resolver_ ? resolver_(first) : std::string{};
        constexpr std::string_view kOptional = "optional<";
        if (declared.size() <= kOptional.size() + 1 ||
            declared.compare(0, kOptional.size(), kOptional) != 0 || declared.back() != '>') {
            return {};
        }
        declared = declared.substr(kOptional.size(), declared.size() - kOptional.size() - 1);
        return join(make(declared_to_type(declared)), infer(*expr.operands[1]));
    }

    Ty call(const Expr& expr) const {
        const std::string_view name = expr.id;
        if (numeric(name)) {
            return expr.operands.size() == 1 ? make(std::string(name)) : Ty{};
        }
        if (name == "floor" || name == "ceil" || name == "round" || name == "toInt" ||
            name == "length" || name == "parseIntOr") {
            return make("int");
        }
        if (name == "toFloat" || name == "parseFloatOr" || name == "hexToHsv") {
            return make("double");
        }
        if ((name == "min" || name == "max" || name == "clamp" || name == "abs") &&
            !expr.operands.empty()) {
            Ty common;
            bool first = true;
            for (const ExprPtr& operand : expr.operands) {
                if (!operand) {
                    return {};
                }
                const Ty type = infer(*operand);
                if (type.known() && !numeric(arithmetic_name(type.name))) {
                    return {};
                }
                common = first ? type : join(common, type);
                first = false;
                if (!common.known()) {
                    return {};
                }
            }
            return common;
        }
        return {};
    }

    const Resolver& resolver_;
    bool lenient_;
};

} // namespace

std::string common_numeric_type(const std::string& left, const std::string& right) {
    const auto a = numeric(arithmetic_name(left));
    const auto b = numeric(arithmetic_name(right));
    if (!a || !b) {
        return {};
    }
    if (!is_integral(*a) || !is_integral(*b)) {
        // Floating: the wider floating operand; an integer operand converts to the floating one.
        if (is_integral(*a)) {
            return std::string(b->name);
        }
        if (is_integral(*b)) {
            return std::string(a->name);
        }
        return std::string(a->bits >= b->bits ? a->name : b->name);
    }
    const NumericType x = promote(*a);
    const NumericType y = promote(*b);
    if (x.kind == y.kind) {
        return result_name(x.bits >= y.bits ? x : y);
    }
    const NumericType& unsigned_type = x.kind == NumericKind::Unsigned ? x : y;
    const NumericType& signed_type = x.kind == NumericKind::Unsigned ? y : x;
    return result_name(unsigned_type.bits >= signed_type.bits ? unsigned_type : signed_type);
}

std::string numeric_expr_type(const Expr& expr,
                              const std::function<std::string(const Expr&)>& ref_type) {
    return Inference(ref_type, false).infer(expr).name;
}

std::string numeric_expr_type_lenient(const Expr& expr,
                                      const std::function<std::string(const Expr&)>& ref_type) {
    const Ty type = Inference(ref_type, true).infer(expr);
    return type.weak ? std::string{} : type.name;
}

} // namespace tessera::compiler::ir
