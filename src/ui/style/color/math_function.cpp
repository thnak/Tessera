// SPDX-License-Identifier: MIT

#include "math_function.hpp"
#include "tessera/detail/text_util.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace tessera::ui::style::detail {
namespace {

using tessera::detail::is_css_whitespace;

constexpr int kMaxDepth = 16;
constexpr double kPi = 3.14159265358979323846;
// What browsers report for an infinite length; larger than any box, and exact enough in a float.
constexpr double kInfinity = 33554428.0;

// The length units a program may hold: those layout and the cascade resolve.
Unit length_unit(std::string_view unit) {
    constexpr std::pair<std::string_view, Unit> kUnits[] = {
        {"px", Unit::Px},       {"em", Unit::Em},       {"rem", Unit::Rem}, {"pt", Unit::Pt},
        {"cqw", Unit::Cqw},     {"cqh", Unit::Cqh},     {"cqi", Unit::Cqi}, {"cqb", Unit::Cqb},
        {"cqmin", Unit::Cqmin}, {"cqmax", Unit::Cqmax}, {"vw", Unit::Vw},   {"vh", Unit::Vh},
        {"vmin", Unit::Vmin},   {"vmax", Unit::Vmax},   {"svw", Unit::Svw}, {"svh", Unit::Svh},
        {"svmin", Unit::Svmin}, {"svmax", Unit::Svmax}, {"lvw", Unit::Lvw}, {"lvh", Unit::Lvh},
        {"lvmin", Unit::Lvmin}, {"lvmax", Unit::Lvmax}, {"dvw", Unit::Dvw}, {"dvh", Unit::Dvh},
        {"dvmin", Unit::Dvmin}, {"dvmax", Unit::Dvmax}};
    for (const auto& [name, value] : kUnits) {
        if (name == unit) {
            return value;
        }
    }
    return Unit::None;
}

class Parser {
public:
    // With a `program`, the context units are accepted and every operand and operation is recorded
    // in postfix order; the computed number is then meaningless and only the type is kept.
    Parser(std::string_view text, MathOptions options, LengthMathValue* program = nullptr)
        : text_(text),
          options_(options),
          program_(program) {}

    // `<name>(...)` taking the whole input.
    std::optional<MathValue> parse_whole() {
        auto value = parse_function(0);
        skip_space();
        if (!value || pos_ != text_.size() || !std::isfinite(value->value)) {
            return std::nullopt;
        }
        return value;
    }

private:
    std::string_view text_;
    std::size_t pos_ = 0;
    MathOptions options_;
    LengthMathValue* program_ = nullptr;

    void emit(LengthMathOp::Code code, double value = 0.0, Unit unit = Unit::None,
              std::size_t count = 0) {
        if (program_ != nullptr && program_->ops.size() <= kMaxLengthMathOps) {
            program_->ops.push_back(LengthMathOp{code, unit, static_cast<std::uint8_t>(count),
                                                 static_cast<float>(value)});
        }
    }

    void skip_space() {
        while (pos_ < text_.size() && is_css_whitespace(text_[pos_])) {
            ++pos_;
        }
    }

    bool consume(char c) {
        skip_space();
        if (pos_ < text_.size() && text_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    std::string identifier() {
        std::string name;
        while (pos_ < text_.size() &&
               ((text_[pos_] >= 'a' && text_[pos_] <= 'z') ||
                (text_[pos_] >= 'A' && text_[pos_] <= 'Z') || text_[pos_] == '-')) {
            name += tessera::detail::ascii_lower(text_[pos_++]);
        }
        return name;
    }

    static bool same_type(const MathValue& a, const MathValue& b) {
        return a.type == b.type;
    }

    std::optional<MathValue> parse_function(int depth) {
        if (depth > kMaxDepth) {
            return std::nullopt;
        }
        skip_space();
        const std::string name = identifier();
        if (name.empty() || !consume('(')) {
            return std::nullopt;
        }
        std::vector<MathValue> args;
        if (name == "calc") {
            auto value = parse_sum(depth + 1);
            if (!value || !consume(')')) {
                return std::nullopt;
            }
            return value;
        }
        if (name != "min" && name != "max" && name != "clamp") {
            return std::nullopt;
        }
        do {
            auto value = parse_sum(depth + 1);
            if (!value) {
                return std::nullopt;
            }
            args.push_back(*value);
        } while (consume(','));
        if (!consume(')')) {
            return std::nullopt;
        }
        const bool uniform = std::all_of(args.begin(), args.end(),
                                         [&](const MathValue& v) { return same_type(v, args[0]); });
        if (!uniform) {
            return std::nullopt;
        }
        MathValue out = args[0];
        if (name == "clamp") {
            if (args.size() != 3) {
                return std::nullopt;
            }
            out.value = std::max(args[0].value, std::min(args[1].value, args[2].value));
            emit(LengthMathOp::Code::Clamp);
            return out;
        }
        if (args.size() > kMaxLengthMathStack) {
            if (program_ != nullptr) {
                return std::nullopt;
            }
        }
        for (const MathValue& v : args) {
            out.value = name == "min" ? std::min(out.value, v.value) : std::max(out.value, v.value);
        }
        emit(name == "min" ? LengthMathOp::Code::Min : LengthMathOp::Code::Max, 0.0, Unit::None,
             args.size());
        return out;
    }

    std::optional<MathValue> parse_sum(int depth) {
        auto left = parse_product(depth);
        while (left) {
            skip_space();
            if (pos_ >= text_.size() || (text_[pos_] != '+' && text_[pos_] != '-')) {
                break;
            }
            // `+` and `-` need whitespace on both sides, so `1px -2px` is not a subtraction.
            const bool spaced = pos_ > 0 && is_css_whitespace(text_[pos_ - 1]) &&
                                pos_ + 1 < text_.size() && is_css_whitespace(text_[pos_ + 1]);
            if (!spaced) {
                return std::nullopt;
            }
            const bool plus = text_[pos_++] == '+';
            auto right = parse_product(depth);
            if (!right || !same_type(*left, *right)) {
                return std::nullopt;
            }
            left->value += plus ? right->value : -right->value;
            emit(plus ? LengthMathOp::Code::Add : LengthMathOp::Code::Sub);
        }
        return left;
    }

    std::optional<MathValue> parse_product(int depth) {
        auto left = parse_factor(depth);
        while (left) {
            skip_space();
            if (pos_ >= text_.size() || (text_[pos_] != '*' && text_[pos_] != '/')) {
                break;
            }
            const bool times = text_[pos_++] == '*';
            auto right = parse_factor(depth);
            if (!right) {
                return std::nullopt;
            }
            if (times) {
                if (left->type == MathType::Number) {
                    left->type = right->type;
                } else if (right->type != MathType::Number) {
                    return std::nullopt;
                }
                left->value *= right->value;
                emit(LengthMathOp::Code::Mul);
            } else {
                if (right->type != MathType::Number || right->value == 0.0) {
                    return std::nullopt;
                }
                left->value /= right->value;
                emit(LengthMathOp::Code::Div);
            }
        }
        return left;
    }

    std::optional<MathValue> parse_factor(int depth) {
        skip_space();
        if (pos_ >= text_.size() || depth > kMaxDepth) {
            return std::nullopt;
        }
        if (text_[pos_] == '(') {
            ++pos_;
            auto value = parse_sum(depth + 1);
            if (!value || !consume(')')) {
                return std::nullopt;
            }
            return value;
        }
        if (options_.infinity && consume_infinity()) {
            emit(LengthMathOp::Code::Number, kInfinity);
            return MathValue{kInfinity, MathType::Number};
        }
        const char c = text_[pos_];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
            return parse_function(depth + 1);
        }
        return parse_dimension();
    }

    bool consume_infinity() {
        constexpr std::string_view kName = "infinity";
        if (text_.substr(pos_, kName.size()) != kName) {
            return false;
        }
        pos_ += kName.size();
        return true;
    }

    std::optional<MathValue> parse_dimension() {
        double number = 0.0;
        const std::string_view rest = text_.substr(pos_);
        const std::string_view suffix = tessera::detail::parse_number(rest, number);
        if (suffix.data() == rest.data() || !std::isfinite(number)) {
            return std::nullopt;
        }
        pos_ += rest.size() - suffix.size();
        std::size_t unit_length = 0;
        if (pos_ < text_.size() && text_[pos_] == '%') {
            ++pos_;
            emit(LengthMathOp::Code::Percent, number);
            return MathValue{number, program_ != nullptr ? MathType::Length : MathType::Percent};
        }
        while (pos_ + unit_length < text_.size() &&
               ((text_[pos_ + unit_length] >= 'a' && text_[pos_ + unit_length] <= 'z') ||
                (text_[pos_ + unit_length] >= 'A' && text_[pos_ + unit_length] <= 'Z'))) {
            ++unit_length;
        }
        std::string unit(text_.substr(pos_, unit_length));
        std::transform(unit.begin(), unit.end(), unit.begin(), tessera::detail::ascii_lower);
        pos_ += unit_length;
        if (unit.empty()) {
            emit(LengthMathOp::Code::Number, number);
            return MathValue{number, MathType::Number};
        }
        if (program_ != nullptr) {
            const Unit length = length_unit(unit);
            if (length == Unit::None) {
                return std::nullopt;
            }
            emit(LengthMathOp::Code::Length, number, length);
            return MathValue{number, MathType::Length};
        }
        if (unit == "px") {
            return MathValue{number, MathType::Length};
        }
        if (unit == "rem" && options_.rem_px > 0.0) {
            return MathValue{number * options_.rem_px, MathType::Length};
        }
        if (unit == "deg") {
            return MathValue{number, MathType::Angle};
        }
        if (unit == "grad") {
            return MathValue{number * 0.9, MathType::Angle};
        }
        if (unit == "rad") {
            return MathValue{number * 180.0 / kPi, MathType::Angle};
        }
        if (unit == "turn") {
            return MathValue{number * 360.0, MathType::Angle};
        }
        return std::nullopt;
    }
};

// The stack a program needs, or 0 when an operation is short of operands (which the grammar never
// produces).
std::size_t stack_need(const LengthMathValue& program) {
    std::size_t depth = 0;
    std::size_t deepest = 0;
    for (const LengthMathOp& op : program.ops) {
        std::size_t taken = 2;
        switch (op.code) {
        case LengthMathOp::Code::Number:
        case LengthMathOp::Code::Length:
        case LengthMathOp::Code::Percent:
            taken = 0;
            break;
        case LengthMathOp::Code::Min:
        case LengthMathOp::Code::Max:
            taken = op.count;
            break;
        case LengthMathOp::Code::Clamp:
            taken = 3;
            break;
        default:
            break;
        }
        if (taken > depth) {
            return 0;
        }
        depth = depth - taken + 1;
        deepest = std::max(deepest, depth);
    }
    return depth == 1 ? deepest : 0;
}

} // namespace

bool is_math_function(std::string_view text) {
    text = tessera::detail::trim(text);
    for (const std::string_view name : {"calc", "min", "max", "clamp"}) {
        if (text.size() > name.size() && text.back() == ')') {
            bool match = true;
            for (std::size_t i = 0; i < name.size(); ++i) {
                match = match && tessera::detail::ascii_lower(text[i]) == name[i];
            }
            if (match && text[name.size()] == '(') {
                return true;
            }
        }
    }
    return false;
}

std::optional<MathValue> evaluate_math_function(std::string_view text, MathOptions options) {
    return Parser(tessera::detail::trim(text), options).parse_whole();
}

std::optional<LengthMathValue> compile_length_math(std::string_view text) {
    LengthMathValue program;
    const auto type = Parser(tessera::detail::trim(text), MathOptions{}, &program).parse_whole();
    if (!type || type->type != MathType::Length || program.ops.size() > kMaxLengthMathOps) {
        return std::nullopt;
    }
    const std::size_t need = stack_need(program);
    if (need == 0 || need > kMaxLengthMathStack) {
        return std::nullopt;
    }
    return program;
}

} // namespace tessera::ui::style::detail
