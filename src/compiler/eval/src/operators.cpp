// SPDX-License-Identifier: MIT

// Operators of the IR expression language with the numeric rules of docs/specs/ir-v1.md
// section 4.1.

#include "operators.hpp"
#include "tessera/compiler/eval/number_text.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

namespace tessera::compiler::eval::detail {
namespace {

constexpr std::int32_t kIntMin = std::numeric_limits<std::int32_t>::min();

// `int` arithmetic wraps modulo 2^32; generated C++ does it in uint32_t so there is no undefined
// behavior, and so does this.
std::int32_t wrap(std::uint32_t value) {
    return static_cast<std::int32_t>(value);
}
std::uint32_t bits(std::int32_t value) {
    return static_cast<std::uint32_t>(value);
}

template<typename T> bool compare(std::string_view op, T left, T right) {
    if (op == "<") {
        return left < right;
    }
    if (op == "<=") {
        return left <= right;
    }
    if (op == ">") {
        return left > right;
    }
    return left >= right;
}

bool is_ordering(std::string_view op) {
    return op == "<" || op == "<=" || op == ">" || op == ">=";
}

// ADR-140 section 2 (#1796): a JSON primitive read from an unknown value compares with the
// corresponding typed literal (`typeof v === "string" && v.kind === "dog"`).
bool json_primitive_equals(const JsonValue& json, const Value& other) {
    switch (json.kind) {
    case JsonValue::Kind::Null:
        return other.is_null();
    case JsonValue::Kind::Bool: {
        const bool* flag = other.as_bool();
        return flag != nullptr && *flag == json.boolean;
    }
    case JsonValue::Kind::Number:
        return other.is_number() && other.number() == json.number;
    case JsonValue::Kind::String: {
        const std::string* text = other.as_string();
        return text != nullptr && *text == json.text;
    }
    case JsonValue::Kind::Array:
    case JsonValue::Kind::Object:
        return false;
    }
    return false;
}

std::expected<Value, EvalError> equality(std::string_view op, const Value& left,
                                         const Value& right) {
    bool equal = false;
    if (left.is_number() && right.is_number()) {
        const std::int32_t* a = left.as_int();
        const std::int32_t* b = right.as_int();
        equal = (a != nullptr && b != nullptr) ? *a == *b : left.number() == right.number();
    } else if (left.as_bool() != nullptr && right.as_bool() != nullptr) {
        equal = *left.as_bool() == *right.as_bool();
    } else if (left.as_string() != nullptr && right.as_string() != nullptr) {
        equal = *left.as_string() == *right.as_string();
    } else if (left.is_null() && right.is_null()) {
        equal = true;
    } else if (left.as_json() != nullptr && right.as_json() != nullptr) {
        equal = identical(left, right);
    } else if (const JsonValue* left_json = left.as_json()) {
        equal = json_primitive_equals(*left_json, right);
    } else if (const JsonValue* right_json = right.as_json()) {
        equal = json_primitive_equals(*right_json, left);
    } else if ((left.as_tuple() != nullptr && right.as_tuple() != nullptr) ||
               (left.as_cast_failure() != nullptr && right.as_cast_failure() != nullptr)) {
        equal = identical(left, right);
    } else if (left.is_null() || right.is_null()) {
        equal = false; // `x != null` over a present record, list or map (#1533)
    } else {
        return fail("TESSERA_IR_EVAL_TYPE", "`" + std::string(op) + "` cannot compare " +
                                                std::string(type_name(left)) + " with " +
                                                std::string(type_name(right)));
    }
    return Value::of_bool(op == "==" ? equal : !equal);
}

std::expected<Value, EvalError> integer_arithmetic(std::string_view op, std::int32_t a,
                                                   std::int32_t b, bool& modulo_zero) {
    if (op == "+") {
        return Value::of_int(wrap(bits(a) + bits(b)));
    }
    if (op == "-") {
        return Value::of_int(wrap(bits(a) - bits(b)));
    }
    if (op == "*") {
        return Value::of_int(wrap(bits(a) * bits(b)));
    }
    // `%`: the sign of the left operand; x % 0 is 0 with a diagnostic; INT_MIN % -1 is 0.
    // `/` on two ints (#1887 slice 5) truncates toward zero; x / 0 is 0 with the same diagnostic
    // and INT_MIN / -1 wraps to INT_MIN, as the generated C++ does.
    if (b == 0) {
        modulo_zero = true;
        return Value::of_int(0);
    }
    if (op == "/") {
        if (a == kIntMin && b == -1) {
            return Value::of_int(kIntMin);
        }
        return Value::of_int(a / b);
    }
    if (a == kIntMin && b == -1) {
        return Value::of_int(0);
    }
    return Value::of_int(a % b);
}

std::expected<Value, EvalError> float_arithmetic(std::string_view op, double a, double b) {
    if (op == "+") {
        return Value::of_float(a + b);
    }
    if (op == "-") {
        return Value::of_float(a - b);
    }
    if (op == "*") {
        return Value::of_float(a * b);
    }
    if (op == "/") {
        return Value::of_float(a / b);
    }
    return Value::of_float(std::fmod(a, b));
}

} // namespace

std::unexpected<EvalError> fail(std::string code, std::string message) {
    return std::unexpected(EvalError{std::move(code), std::move(message)});
}

std::expected<Value, EvalError> apply_binary(std::string_view op, const Value& left,
                                             const Value& right, bool& modulo_zero) {
    if (op == "==" || op == "!=") {
        return equality(op, left, right);
    }
    // `+` with a string on either side concatenates (ir-v1-expr.md section 4.1, issues #1250 and
    // #1745): the JS rule. The other side formats exactly like a template substitution, so
    // `"translateX(" + toInt(x) + "%)"` and `count + "a"` evaluate here and generate the same
    // bytes in C++ (format_value). A side with no text form (bool, list, record) still errors.
    if (op == "+") {
        const std::string* left_text = left.as_string();
        const std::string* right_text = right.as_string();
        if (left_text != nullptr || right_text != nullptr) {
            auto left_piece = template_text(left);
            if (!left_piece) {
                return fail(left_piece.error().code,
                            "`+` cannot concatenate " + std::string(type_name(left)) + " and " +
                                std::string(type_name(right)) + ": " + left_piece.error().message);
            }
            auto right_piece = template_text(right);
            if (!right_piece) {
                return fail(right_piece.error().code,
                            "`+` cannot concatenate " + std::string(type_name(left)) + " and " +
                                std::string(type_name(right)) + ": " + right_piece.error().message);
            }
            return Value::of_string(*left_piece + *right_piece);
        }
    }
    if (!left.is_number() || !right.is_number()) {
        return fail("TESSERA_IR_EVAL_TYPE", "`" + std::string(op) + "` needs two numbers, got " +
                                                std::string(type_name(left)) + " and " +
                                                std::string(type_name(right)));
    }
    const std::int32_t* a = left.as_int();
    const std::int32_t* b = right.as_int();
    const bool both_int = a != nullptr && b != nullptr;
    if (is_ordering(op)) {
        return Value::of_bool(both_int ? compare(op, *a, *b)
                                       : compare(op, left.number(), right.number()));
    }
    if (op == "+" || op == "-" || op == "*" || op == "%" || op == "/") {
        if (both_int) {
            return integer_arithmetic(op, *a, *b, modulo_zero);
        }
        return float_arithmetic(op, left.number(), right.number());
    }
    return fail("TESSERA_IR_EVAL_OPERATOR", "unknown binary operator `" + std::string(op) + "`");
}

std::expected<Value, EvalError> apply_unary(std::string_view op, const Value& value) {
    if (op == "typeof") {
        // ADR-140 section 2 (#1796): JavaScript `typeof` names.
        return Value::of_string(std::string(typeof_name(value)));
    }
    if (op == "!") {
        if (const bool* flag = value.as_bool()) {
            return Value::of_bool(!*flag);
        }
        return fail("TESSERA_IR_EVAL_TYPE",
                    "`!` needs a bool, got " + std::string(type_name(value)));
    }
    if (op != "-" && op != "+") {
        return fail("TESSERA_IR_EVAL_OPERATOR", "unknown unary operator `" + std::string(op) + "`");
    }
    if (const std::int32_t* integer = value.as_int()) {
        // -INT_MIN wraps to INT_MIN.
        return Value::of_int(op == "-" ? wrap(0U - bits(*integer)) : *integer);
    }
    if (const double* number = value.as_float()) {
        return Value::of_float(op == "-" ? -*number : *number);
    }
    return fail("TESSERA_IR_EVAL_TYPE",
                "`" + std::string(op) + "` needs a number, got " + std::string(type_name(value)));
}

bool values_equal(const Value& a, const Value& b) {
    if (a.is_number() && b.is_number()) {
        return a.number() == b.number();
    }
    if (const JsonValue* json = a.as_json(); json != nullptr && b.as_json() == nullptr) {
        return json_primitive_equals(*json, b);
    }
    if (const JsonValue* json = b.as_json(); json != nullptr && a.as_json() == nullptr) {
        return json_primitive_equals(*json, a);
    }
    return identical(a, b);
}

std::optional<int> compare_order(const Value& left, const Value& right) {
    if (left.is_number() && right.is_number()) {
        const double a = left.number();
        const double b = right.number();
        if (std::isnan(a) || std::isnan(b)) {
            if (std::isnan(a) && std::isnan(b)) {
                return 0;
            }
            return std::isnan(a) ? 1 : -1;
        }
        if (a < b) {
            return -1;
        }
        return b < a ? 1 : 0;
    }
    const std::string* left_text = left.as_string();
    const std::string* right_text = right.as_string();
    if (left_text != nullptr && right_text != nullptr) {
        const int order = left_text->compare(*right_text);
        return order < 0 ? -1 : (order > 0 ? 1 : 0);
    }
    const bool* left_flag = left.as_bool();
    const bool* right_flag = right.as_bool();
    if (left_flag != nullptr && right_flag != nullptr) {
        if (*left_flag == *right_flag) {
            return 0;
        }
        return *left_flag ? 1 : -1;
    }
    return std::nullopt;
}

std::expected<std::string, EvalError> template_text(const Value& value) {
    if (const std::string* text = value.as_string()) {
        return *text;
    }
    if (const std::int32_t* integer = value.as_int()) {
        return int_text(*integer);
    }
    if (const double* number = value.as_float()) {
        return float_text(*number);
    }
    // ADR-140 section 3.3 (#1798): a dynamic JSON primitive, a Date or a JSON/list/record value in
    // a template has the text `String(value)` gives it; a plain bool, null or function still has
    // no text form, matching the generated C++ template rules.
    if (const JsonValue* json = value.as_json()) {
        switch (json->kind) {
        case JsonValue::Kind::Null:
            return std::string("null");
        case JsonValue::Kind::Bool:
            return std::string(json->boolean ? "true" : "false");
        case JsonValue::Kind::Number:
            return float_text(json->number);
        case JsonValue::Kind::String:
            return json->text;
        case JsonValue::Kind::Array:
        case JsonValue::Kind::Object:
            break;
        }
    }
    if (value.as_date() != nullptr) {
        return string_from_value(value);
    }
    if (value.as_list() != nullptr || value.as_tuple() != nullptr || value.as_record() != nullptr ||
        value.as_map() != nullptr || value.as_json() != nullptr) {
        auto text = string_from_value(value);
        if (!text) {
            return std::unexpected(std::move(text.error()));
        }
        return std::move(*text);
    }
    return fail("TESSERA_IR_EVAL_TYPE",
                "a " + std::string(type_name(value)) + " has no text form in a template");
}

} // namespace tessera::compiler::eval::detail
