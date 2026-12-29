// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/parse_counters.hpp"
#include "tessera/foundation/value/transform_types.hpp"
#include "tessera/ui/style/transform/transform.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace tessera::ui::style {

using tessera::detail::lower;
using tessera::detail::trim;
namespace {

using rendering::rhi::Mat3;

// Fixed-capacity list: transform arguments and origin tokens are a handful long, and a heap
// vector per parsed function was an allocation on every animated frame (#701). Pushes past the
// capacity are counted but dropped, so a caller rejecting a too-long list still sees the true size.
template<typename T, std::size_t N> class SmallList {
public:
    void push_back(T value) {
        if (count_ < N) {
            items_[count_] = std::move(value);
        }
        ++count_;
    }
    [[nodiscard]] std::size_t size() const noexcept {
        return count_;
    }
    [[nodiscard]] bool empty() const noexcept {
        return count_ == 0;
    }
    const T& operator[](std::size_t i) const {
        return items_[i];
    }

private:
    T items_[N]{};
    std::size_t count_ = 0;
};

using Arguments = SmallList<std::string_view, 8>;

constexpr float kPi = 3.14159265358979323846f;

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

bool ends_with(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

// `px`, `rem`, `%` (of `reference`) or a bare 0.
bool parse_length(std::string_view text, float reference, float& px) {
    tessera::ui::style::count_parse(tessera::ui::style::ParseKind::Length);
    const std::string token = lower(trim(text));
    const std::string_view view = token;
    float value = 0.0f;
    if (ends_with(view, "px")) {
        if (!parse_float(view.substr(0, view.size() - 2), value)) {
            return false;
        }
        px = value;
        return true;
    }
    if (ends_with(view, "rem")) {
        const bool ok = parse_float(view.substr(0, view.size() - 3), value);
        px = value * 16.0f;
        return ok;
    }
    if (ends_with(view, "%")) {
        if (!parse_float(view.substr(0, view.size() - 1), value)) {
            return false;
        }
        px = reference * value / 100.0f;
        return true;
    }
    if (parse_float(view, value) && value == 0.0f) {
        px = 0.0f;
        return true;
    }
    return false;
}

bool parse_angle(std::string_view text, float& radians) {
    const std::string token = lower(trim(text));
    const std::string_view view = token;
    float value = 0.0f;
    struct Unit {
        std::string_view suffix;
        float to_radians;
    };
    // "grad" and "rad" share a suffix: "grad" must be tested before "rad".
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

Arguments split_arguments(std::string_view text) {
    Arguments arguments;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == ',') {
            arguments.push_back(trim(text.substr(start, i - start)));
            start = i + 1;
        }
    }
    return arguments;
}

// CSS matrix(a, b, c, d, e, f): x' = a x + c y + e, y' = b x + d y + f.
Mat3 matrix(float a, float b, float c, float d, float e, float f) {
    Mat3 result;
    result.m[0] = a;
    result.m[1] = c;
    result.m[2] = e;
    result.m[3] = b;
    result.m[4] = d;
    result.m[5] = f;
    return result;
}

bool parse_translate(const std::string& name, const Arguments& args, float width, float height,
                     Mat3& out) {
    float x = 0.0f;
    float y = 0.0f;
    if (name == "translate") {
        if (args.empty() || args.size() > 2 || !parse_length(args[0], width, x) ||
            (args.size() == 2 && !parse_length(args[1], height, y))) {
            return false;
        }
    } else if (name == "translatex") {
        if (args.size() != 1 || !parse_length(args[0], width, x)) {
            return false;
        }
    } else {
        if (args.size() != 1 || !parse_length(args[0], height, y)) {
            return false;
        }
    }
    out = Mat3::translation(x, y);
    return true;
}

bool parse_scale(const std::string& name, const Arguments& args, Mat3& out) {
    float x = 1.0f;
    float y = 1.0f;
    if (name == "scale") {
        if (args.empty() || args.size() > 2 || !parse_float(args[0], x)) {
            return false;
        }
        y = x;
        if (args.size() == 2 && !parse_float(args[1], y)) {
            return false;
        }
    } else if (name == "scalex") {
        if (args.size() != 1 || !parse_float(args[0], x)) {
            return false;
        }
    } else {
        if (args.size() != 1 || !parse_float(args[0], y)) {
            return false;
        }
    }
    out = Mat3::scale(x, y);
    return true;
}

bool parse_skew(const std::string& name, const Arguments& args, Mat3& out) {
    float x = 0.0f;
    float y = 0.0f;
    if (name == "skew") {
        if (args.empty() || args.size() > 2 || !parse_angle(args[0], x) ||
            (args.size() == 2 && !parse_angle(args[1], y))) {
            return false;
        }
    } else if (name == "skewx") {
        if (args.size() != 1 || !parse_angle(args[0], x)) {
            return false;
        }
    } else {
        if (args.size() != 1 || !parse_angle(args[0], y)) {
            return false;
        }
    }
    out = matrix(1.0f, std::tan(y), std::tan(x), 1.0f, 0.0f, 0.0f);
    return true;
}

bool parse_function(const std::string& name, const Arguments& args, float width, float height,
                    Mat3& out) {
    if (name == "translate" || name == "translatex" || name == "translatey") {
        return parse_translate(name, args, width, height, out);
    }
    if (name == "scale" || name == "scalex" || name == "scaley") {
        return parse_scale(name, args, out);
    }
    if (name == "skew" || name == "skewx" || name == "skewy") {
        return parse_skew(name, args, out);
    }
    if (name == "rotate") {
        float radians = 0.0f;
        if (args.size() != 1 || !parse_angle(args[0], radians)) {
            return false;
        }
        out = Mat3::rotation(radians);
        return true;
    }
    if (name == "matrix") {
        float v[6] = {};
        if (args.size() != 6) {
            return false;
        }
        for (std::size_t i = 0; i < 6; ++i) {
            if (!parse_float(args[i], v[i])) {
                return false;
            }
        }
        out = matrix(v[0], v[1], v[2], v[3], v[4], v[5]);
        return true;
    }
    return false;
}

// One origin component: a keyword, or a px/% length of `reference`.
bool parse_origin_component(const std::string& token, float reference, bool horizontal, float& px) {
    if (token == "center") {
        px = reference * 0.5f;
        return true;
    }
    if (token == (horizontal ? "left" : "top")) {
        px = 0.0f;
        return true;
    }
    if (token == (horizontal ? "right" : "bottom")) {
        px = reference;
        return true;
    }
    return parse_length(token, reference, px);
}

bool resolve_origin(std::string_view origin, float width, float height, float& ox, float& oy) {
    SmallList<std::string, 3> parts;
    std::size_t start = std::string_view::npos;
    for (std::size_t i = 0; i <= origin.size(); ++i) {
        const bool space =
            i == origin.size() || std::isspace(static_cast<unsigned char>(origin[i])) != 0;
        if (!space && start == std::string_view::npos) {
            start = i;
        } else if (space && start != std::string_view::npos) {
            parts.push_back(lower(origin.substr(start, i - start)));
            start = std::string_view::npos;
        }
    }
    if (parts.empty()) {
        ox = width * 0.5f;
        oy = height * 0.5f;
        return true;
    }
    if (parts.size() > 2) {
        return false;
    }
    if (parts.size() == 1) {
        if (parts[0] == "top" || parts[0] == "bottom") {
            ox = width * 0.5f;
            return parse_origin_component(parts[0], height, false, oy);
        }
        oy = height * 0.5f;
        return parse_origin_component(parts[0], width, true, ox);
    }
    // Two values: keywords may come in either order ("top left"); lengths are x then y.
    std::string first = parts[0];
    std::string second = parts[1];
    if (first == "top" || first == "bottom" || second == "left" || second == "right") {
        std::swap(first, second);
    }
    return parse_origin_component(first, width, true, ox) &&
           parse_origin_component(second, height, false, oy);
}

// Whitespace-separated tokens of an individual transform property value (at most four are kept;
// a longer list is only ever rejected, so the true count is what matters).
SmallList<std::string, 4> split_words(std::string_view text) {
    SmallList<std::string, 4> words;
    std::size_t start = std::string_view::npos;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const bool space =
            i == text.size() || std::isspace(static_cast<unsigned char>(text[i])) != 0;
        if (!space && start == std::string_view::npos) {
            start = i;
        } else if (space && start != std::string_view::npos) {
            words.push_back(lower(text.substr(start, i - start)));
            start = std::string_view::npos;
        }
    }
    return words;
}

bool is_none_or_empty(std::string_view text) {
    const std::string value = lower(trim(text));
    return value.empty() || value == "none";
}

// `<number> | <percentage>`: scale factors take either (`50%` is 0.5).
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

// `translate: none | <length-percentage> [<length-percentage>]`. The three-value (z) form is 3D.
bool parse_translate_property(std::string_view value, float width, float height, Mat3& out) {
    out = Mat3::identity();
    if (is_none_or_empty(value)) {
        return true;
    }
    const auto words = split_words(value);
    float x = 0.0f;
    float y = 0.0f;
    if (words.size() > 2 || !parse_length(words[0], width, x) ||
        (words.size() == 2 && !parse_length(words[1], height, y))) {
        return false;
    }
    out = Mat3::translation(x, y);
    return true;
}

// `rotate: none | <angle> | z <angle>` (the axis forms `x`, `y` and a vector are 3D).
bool parse_rotate_property(std::string_view value, Mat3& out) {
    out = Mat3::identity();
    if (is_none_or_empty(value)) {
        return true;
    }
    const auto words = split_words(value);
    float radians = 0.0f;
    bool ok = false;
    if (words.size() == 1) {
        ok = parse_angle(words[0], radians);
    } else if (words.size() == 2 && words[0] == "z") {
        ok = parse_angle(words[1], radians);
    } else if (words.size() == 2 && words[1] == "z") {
        ok = parse_angle(words[0], radians);
    }
    if (ok) {
        out = Mat3::rotation(radians);
    }
    return ok;
}

// `scale: none | <number-percentage>{1,2}` (a third value is the 3D z factor).
bool parse_scale_property(std::string_view value, Mat3& out) {
    out = Mat3::identity();
    if (is_none_or_empty(value)) {
        return true;
    }
    const auto words = split_words(value);
    float x = 1.0f;
    float y = 1.0f;
    if (words.size() > 2 || !parse_scale_factor(words[0], x)) {
        return false;
    }
    y = x;
    if (words.size() == 2 && !parse_scale_factor(words[1], y)) {
        return false;
    }
    out = Mat3::scale(x, y);
    return true;
}

} // namespace

std::optional<Mat3> compute_transform(std::string_view transform, std::string_view origin,
                                      float width, float height) {
    const std::string_view text = trim(transform);
    if (text.empty() || lower(text) == "none") {
        return Mat3::identity();
    }

    Mat3 total = Mat3::identity();
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i])) != 0) {
            ++i;
        }
        if (i >= text.size()) {
            break;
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
        Mat3 next;
        if (!parse_function(name, args, width, height, next)) {
            return std::nullopt;
        }
        total = total * next;
        i = close + 1;
    }

    float ox = width * 0.5f;
    float oy = height * 0.5f;
    if (!resolve_origin(origin, width, height, ox, oy)) {
        ox = width * 0.5f;
        oy = height * 0.5f;
    }
    return Mat3::translation(ox, oy) * total * Mat3::translation(-ox, -oy);
}

std::optional<Mat3> compute_transform(std::string_view transform, std::string_view origin,
                                      const IndividualTransforms& individual, float width,
                                      float height) {
    // CSS Transforms 2 section 13: translate, then rotate, then scale, then the `transform` list,
    // all inside the one origin. An invalid individual value counts as absent (the declaration
    // validator already refuses it, so this only guards a stray value from another source).
    Mat3 translate = Mat3::identity();
    Mat3 rotate = Mat3::identity();
    Mat3 scale = Mat3::identity();
    if (!parse_translate_property(individual.translate, width, height, translate)) {
        translate = Mat3::identity();
    }
    if (!parse_rotate_property(individual.rotate, rotate)) {
        rotate = Mat3::identity();
    }
    if (!parse_scale_property(individual.scale, scale)) {
        scale = Mat3::identity();
    }
    const Mat3 properties = translate * rotate * scale;
    // The list is unchanged when invalid: the individual properties still apply, as in CSS where
    // each property is its own declaration.
    const std::optional<Mat3> list = compute_transform(transform, origin, width, height);
    float ox = width * 0.5f;
    float oy = height * 0.5f;
    if (!resolve_origin(origin, width, height, ox, oy)) {
        ox = width * 0.5f;
        oy = height * 0.5f;
    }
    const Mat3 about = Mat3::translation(ox, oy) * properties * Mat3::translation(-ox, -oy);
    return list ? about * *list : about;
}

bool valid_individual_transform(std::string_view property, std::string_view value) {
    Mat3 ignored;
    if (property == "translate") {
        return parse_translate_property(value, 0.0f, 0.0f, ignored);
    }
    if (property == "rotate") {
        return parse_rotate_property(value, ignored);
    }
    return property == "scale" && parse_scale_property(value, ignored);
}

} // namespace tessera::ui::style
