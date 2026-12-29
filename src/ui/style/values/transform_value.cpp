// SPDX-License-Identifier: MIT
//
// Parsed transform-family values (ADR-085 slice 5), split from transform.cpp for the source-size
// budget. The text overloads in transform.cpp stay for animation interpolation and raw styles.

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/parse_counters.hpp"
#include "tessera/foundation/value/transform_types.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/style/values/transform_parse.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui::style {

using tessera::detail::lower;
using tessera::detail::trim;
namespace {

using rendering::rhi::Mat3;

constexpr float kPi = 3.14159265358979323846f;

bool ends_with(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

bool parse_float(std::string_view text, float& value) {
    const std::string token(trim(text));
    if (token.empty()) {
        return false;
    }
    char* end = nullptr;
    const float parsed = std::strtof(token.c_str(), &end);
    if (end == nullptr || *end != '\0' || !std::isfinite(parsed)) {
        return false;
    }
    value = parsed;
    return true;
}

bool parse_angle(std::string_view text, float& radians) {
    const std::string token = lower(trim(text));
    const std::string_view view = token;
    float value = 0.0f;
    struct Unit {
        std::string_view suffix;
        float to_radians;
    };
    constexpr Unit kUnits[] = {
        {"grad", kPi / 200.0f}, {"deg", kPi / 180.0f}, {"turn", 2.0f * kPi}, {"rad", 1.0f}};
    for (const Unit& unit : kUnits) {
        if (ends_with(view, unit.suffix)) {
            if (!parse_float(view.substr(0, view.size() - unit.suffix.size()), value)) {
                return false;
            }
            radians = value * unit.to_radians;
            return true;
        }
    }
    if (parse_float(view, value) && value == 0.0f) {
        radians = 0.0f;
        return true;
    }
    return false;
}

// A `<length-percentage>` kept unresolved: px or a bare 0, or a percentage as written.
bool parse_length_spec(std::string_view text, float& value, bool& percent, bool count) {
    if (count) {
        count_parse(ParseKind::Length);
    }
    const std::string token = lower(trim(text));
    const std::string_view view = token;
    percent = false;
    float parsed = 0.0f;
    if (ends_with(view, "px")) {
        if (!parse_float(view.substr(0, view.size() - 2), parsed)) {
            return false;
        }
        value = parsed;
        return true;
    }
    if (ends_with(view, "rem")) {
        if (!parse_float(view.substr(0, view.size() - 3), parsed)) {
            return false;
        }
        value = parsed * 16.0f;
        return true;
    }
    if (ends_with(view, "%")) {
        if (!parse_float(view.substr(0, view.size() - 1), parsed)) {
            return false;
        }
        value = parsed;
        percent = true;
        return true;
    }
    if (parse_float(view, parsed) && parsed == 0.0f) {
        value = 0.0f;
        return true;
    }
    return false;
}

bool parse_scale_factor(std::string_view text, float& factor) {
    const std::string_view token = trim(text);
    if (ends_with(token, "%")) {
        if (!parse_float(token.substr(0, token.size() - 1), factor)) {
            return false;
        }
        factor /= 100.0f;
        return true;
    }
    return parse_float(token, factor);
}

struct Arguments {
    std::array<std::string_view, 8> items{};
    std::size_t count = 0;

    void push(std::string_view item) {
        if (count < items.size()) {
            items[count] = item;
        }
        ++count;
    }
    [[nodiscard]] bool empty() const noexcept {
        return count == 0;
    }
    [[nodiscard]] std::size_t size() const noexcept {
        return count;
    }
    [[nodiscard]] std::string_view operator[](std::size_t index) const {
        return items[index];
    }
};

Arguments split_arguments(std::string_view text) {
    Arguments arguments;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == ',') {
            arguments.push(text.substr(start, i - start));
            start = i + 1;
        }
    }
    return arguments;
}

std::array<std::string_view, 4> split_words(std::string_view text, std::size_t& count) {
    std::array<std::string_view, 4> words{};
    count = 0;
    std::size_t start = std::string_view::npos;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const bool space =
            i == text.size() || std::isspace(static_cast<unsigned char>(text[i])) != 0;
        if (!space && start == std::string_view::npos) {
            start = i;
        } else if (space && start != std::string_view::npos) {
            if (count < words.size()) {
                words[count] = text.substr(start, i - start);
            }
            ++count;
            start = std::string_view::npos;
        }
    }
    return words;
}

bool is_none_or_empty(std::string_view text) {
    const std::string value = lower(trim(text));
    return value.empty() || value == "none";
}

bool parse_op(const std::string& name, const Arguments& args, TransformOp& out, bool count) {
    out = TransformOp{};
    float x = 0.0f;
    float y = 0.0f;
    bool x_percent = false;
    bool y_percent = false;
    if (name == "translate" || name == "translatex" || name == "translatey") {
        out.kind = TransformOp::Kind::Translate;
        out.form = name == "translatex"   ? TransformOp::Form::X
                   : name == "translatey" ? TransformOp::Form::Y
                                          : TransformOp::Form::Default;
        out.argc = static_cast<std::uint8_t>(args.size());
        if (name == "translate") {
            if (args.empty() || args.size() > 2 ||
                !parse_length_spec(args[0], x, x_percent, count) ||
                (args.size() == 2 && !parse_length_spec(args[1], y, y_percent, count))) {
                return false;
            }
        } else if (name == "translatex") {
            if (args.size() != 1 || !parse_length_spec(args[0], x, x_percent, count)) {
                return false;
            }
        } else {
            if (args.size() != 1 || !parse_length_spec(args[0], y, y_percent, count)) {
                return false;
            }
        }
        out.args[0] = x;
        out.args[1] = y;
        out.percent_mask = static_cast<std::uint8_t>((x_percent ? 1u : 0u) | (y_percent ? 2u : 0u));
        return true;
    }
    if (name == "scale" || name == "scalex" || name == "scaley") {
        out.kind = TransformOp::Kind::Scale;
        out.form = name == "scalex"   ? TransformOp::Form::X
                   : name == "scaley" ? TransformOp::Form::Y
                                      : TransformOp::Form::Default;
        out.argc = static_cast<std::uint8_t>(args.size());
        float sx = 1.0f;
        float sy = 1.0f;
        if (name == "scale") {
            if (args.empty() || args.size() > 2 || !parse_scale_factor(args[0], sx)) {
                return false;
            }
            sy = sx;
            if (args.size() == 2 && !parse_scale_factor(args[1], sy)) {
                return false;
            }
        } else if (name == "scalex") {
            if (args.size() != 1 || !parse_scale_factor(args[0], sx)) {
                return false;
            }
        } else {
            if (args.size() != 1 || !parse_scale_factor(args[0], sy)) {
                return false;
            }
        }
        out.args[0] = sx;
        out.args[1] = sy;
        return true;
    }
    if (name == "skew" || name == "skewx" || name == "skewy") {
        out.kind = TransformOp::Kind::Skew;
        out.form = name == "skewx"   ? TransformOp::Form::X
                   : name == "skewy" ? TransformOp::Form::Y
                                     : TransformOp::Form::Default;
        out.argc = static_cast<std::uint8_t>(args.size());
        float ax = 0.0f;
        float ay = 0.0f;
        if (name == "skew") {
            if (args.empty() || args.size() > 2 || !parse_angle(args[0], ax) ||
                (args.size() == 2 && !parse_angle(args[1], ay))) {
                return false;
            }
        } else if (name == "skewx") {
            if (args.size() != 1 || !parse_angle(args[0], ax)) {
                return false;
            }
        } else {
            if (args.size() != 1 || !parse_angle(args[0], ay)) {
                return false;
            }
        }
        out.args[0] = ax;
        out.args[1] = ay;
        return true;
    }
    if (name == "rotate") {
        float radians = 0.0f;
        if (args.size() != 1 || !parse_angle(args[0], radians)) {
            return false;
        }
        out.kind = TransformOp::Kind::Rotate;
        out.form = TransformOp::Form::Default;
        out.argc = 1;
        out.args[0] = radians;
        return true;
    }
    if (name == "matrix") {
        if (args.size() != 6) {
            return false;
        }
        out.kind = TransformOp::Kind::Matrix;
        out.form = TransformOp::Form::Default;
        out.argc = 6;
        for (std::size_t i = 0; i < 6; ++i) {
            if (!parse_float(args[i], out.args[i])) {
                return false;
            }
        }
        return true;
    }
    return false;
}

bool parse_origin_token(std::string_view token, bool horizontal, TransformOriginComponent& out,
                        bool count) {
    float value = 0.0f;
    bool percent = false;
    if (parse_length_spec(token, value, percent, count)) {
        out = TransformOriginComponent{};
        out.kind = TransformOriginComponent::Kind::Value;
        out.value = value;
        out.percent = percent;
        return true;
    }
    const std::string word = lower(trim(token));
    if (word == "center") {
        out = TransformOriginComponent{};
        out.kind = TransformOriginComponent::Kind::Center;
        out.value = 50.0f;
        out.percent = true;
        return true;
    }
    if (word == (horizontal ? "left" : "top")) {
        out = TransformOriginComponent{};
        out.kind = TransformOriginComponent::Kind::Start;
        out.value = 0.0f;
        out.percent = false;
        return true;
    }
    if (word == (horizontal ? "right" : "bottom")) {
        out = TransformOriginComponent{};
        out.kind = TransformOriginComponent::Kind::End;
        out.value = 100.0f;
        out.percent = true;
        return true;
    }
    return false;
}

} // namespace

std::optional<TransformValue> parse_transform_value(std::string_view transform, bool count) {
    const std::string_view text = trim(transform);
    if (text.empty() || lower(text) == "none") {
        return std::nullopt;
    }
    TransformValue out;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i])) != 0) {
            ++i;
        }
        if (i >= text.size()) {
            break;
        }
        if (out.count >= kMaxTransformOps) {
            return std::nullopt;
        }
        const std::size_t name_begin = i;
        while (i < text.size() && text[i] != '(' &&
               std::isspace(static_cast<unsigned char>(text[i])) == 0) {
            ++i;
        }
        if (i >= text.size() || text[i] != '(') {
            return std::nullopt;
        }
        const std::string name = lower(text.substr(name_begin, i - name_begin));
        const std::size_t close = text.find(')', i);
        if (close == std::string_view::npos) {
            return std::nullopt;
        }
        const Arguments args = split_arguments(text.substr(i + 1, close - i - 1));
        TransformOp op;
        if (!parse_op(name, args, op, count)) {
            return std::nullopt;
        }
        out.ops[out.count++] = op;
        i = close + 1;
    }
    return out.count == 0 ? std::nullopt : std::optional<TransformValue>{out};
}

std::optional<TransformOriginValue> parse_transform_origin_value(std::string_view origin,
                                                                 bool count) {
    std::size_t word_count = 0;
    const auto words = split_words(origin, word_count);
    if (word_count > 2 || word_count > words.size()) {
        return std::nullopt;
    }
    TransformOriginValue out;
    out.x.kind = TransformOriginComponent::Kind::Center;
    out.x.value = 50.0f;
    out.x.percent = true;
    out.y = out.x;
    if (word_count == 0) {
        return out;
    }
    if (word_count == 1) {
        const std::string first = lower(trim(words[0]));
        if (first == "top" || first == "bottom") {
            return parse_origin_token(words[0], false, out.y, count)
                       ? std::optional<TransformOriginValue>{out}
                       : std::nullopt;
        }
        return parse_origin_token(words[0], true, out.x, count)
                   ? std::optional<TransformOriginValue>{out}
                   : std::nullopt;
    }
    std::string_view first = words[0];
    std::string_view second = words[1];
    const std::string first_word = lower(trim(first));
    const std::string second_word = lower(trim(second));
    if (first_word == "top" || first_word == "bottom" || second_word == "left" ||
        second_word == "right") {
        std::swap(first, second);
    }
    if (!parse_origin_token(first, true, out.x, count) ||
        !parse_origin_token(second, false, out.y, count)) {
        return std::nullopt;
    }
    return out;
}

std::optional<TranslateValue> parse_translate_value(std::string_view value, bool count) {
    if (is_none_or_empty(value)) {
        return std::nullopt;
    }
    std::size_t word_count = 0;
    const auto words = split_words(value, word_count);
    if (word_count == 0 || word_count > 2 || word_count > words.size()) {
        return std::nullopt;
    }
    TranslateValue out;
    if (!parse_length_spec(words[0], out.x, out.x_percent, count)) {
        return std::nullopt;
    }
    if (word_count == 2 && !parse_length_spec(words[1], out.y, out.y_percent, count)) {
        return std::nullopt;
    }
    return out;
}

std::optional<RotateValue> parse_rotate_value(std::string_view value) {
    if (is_none_or_empty(value)) {
        return std::nullopt;
    }
    std::size_t count = 0;
    const auto words = split_words(value, count);
    if (count == 0 || count > 2 || count > words.size()) {
        return std::nullopt;
    }
    RotateValue out;
    bool ok = false;
    if (count == 1) {
        ok = parse_angle(words[0], out.radians);
    } else if (lower(trim(words[0])) == "z") {
        ok = parse_angle(words[1], out.radians);
    } else if (lower(trim(words[1])) == "z") {
        ok = parse_angle(words[0], out.radians);
    }
    if (!ok) {
        return std::nullopt;
    }
    return out;
}

std::optional<ScaleValue> parse_scale_value(std::string_view value) {
    if (is_none_or_empty(value)) {
        return std::nullopt;
    }
    std::size_t count = 0;
    const auto words = split_words(value, count);
    if (count == 0 || count > 2 || count > words.size()) {
        return std::nullopt;
    }
    ScaleValue out;
    if (!parse_scale_factor(words[0], out.x)) {
        return std::nullopt;
    }
    out.y = out.x;
    if (count == 2 && !parse_scale_factor(words[1], out.y)) {
        return std::nullopt;
    }
    return out;
}

} // namespace tessera::ui::style
