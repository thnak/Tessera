// SPDX-License-Identifier: MIT

#include "math_function.hpp"
#include "tessera/detail/text_util.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace tessera::ui::style::detail {
namespace {

using tessera::detail::is_css_whitespace;

constexpr int kMaxDepth = 16;
constexpr double kPi = 3.14159265358979323846;
// What browsers report for an infinite length; larger than any box, and exact enough in a float.
constexpr double kInfinity = 33554428.0;

class Parser {
public:
    Parser(std::string_view text, MathOptions options)
        : text_(text),
          options_(options) {}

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
            return out;
        }
        for (const MathValue& v : args) {
            out.value = name == "min" ? std::min(out.value, v.value) : std::max(out.value, v.value);
        }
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
            } else {
                if (right->type != MathType::Number || right->value == 0.0) {
                    return std::nullopt;
                }
                left->value /= right->value;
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
            return MathValue{number, MathType::Percent};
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
            return MathValue{number, MathType::Number};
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

} // namespace tessera::ui::style::detail
