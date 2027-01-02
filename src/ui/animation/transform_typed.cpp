// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/style/values/transform_parse.hpp"
#include "transform_typed.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace tessera::ui::animation {
namespace {

constexpr std::size_t kMaxFunctions = 8;

// Function-by-function interpolation keeps the text interpolator's precision contract: every
// argument is written with `%.4f`, so the matrix the paint pass resolves matches the CSS text it
// used to re-parse.
float round_argument(double value) {
    if (std::abs(value) < 0.00005) {
        return 0.0f;
    }
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", value);
    return std::strtof(buffer, nullptr);
}

void append_number(std::string& out, double value) {
    if (std::abs(value) < 0.00005) {
        out += '0';
        return;
    }
    char buffer[64] = {};
    int length = std::snprintf(buffer, sizeof(buffer), "%.4f", value);
    while (length > 0 && buffer[length - 1] == '0') {
        --length;
    }
    if (length > 0 && buffer[length - 1] == '.') {
        --length;
    }
    out.append(buffer, static_cast<std::size_t>(length));
}

std::string_view function_name(style::TransformOp::Kind kind, style::TransformOp::Form form) {
    switch (kind) {
    case style::TransformOp::Kind::Translate:
        return form == style::TransformOp::Form::X   ? "translateX"
               : form == style::TransformOp::Form::Y ? "translateY"
                                                     : "translate";
    case style::TransformOp::Kind::Scale:
        return form == style::TransformOp::Form::X   ? "scaleX"
               : form == style::TransformOp::Form::Y ? "scaleY"
                                                     : "scale";
    case style::TransformOp::Kind::Skew:
        return form == style::TransformOp::Form::X   ? "skewX"
               : form == style::TransformOp::Form::Y ? "skewY"
                                                     : "skew";
    case style::TransformOp::Kind::Rotate:
        return "rotate";
    case style::TransformOp::Kind::Matrix:
        return "matrix";
    }
    return "";
}

// Argument slots a function holds. The parser keeps x at 0 and y at 1 whatever the authored form:
// `translateY(b)` is (0, b), and `scale(s)` and `translate(a)` fill both.
std::size_t argument_slots(style::TransformOp::Kind kind) {
    switch (kind) {
    case style::TransformOp::Kind::Rotate:
        return 1;
    case style::TransformOp::Kind::Matrix:
        return 6;
    default:
        return 2;
    }
}

// The identity function that pairs with `op` when the other list is `none` or shorter.
style::TransformOp identity_of(style::TransformOp op) {
    op.args.fill(op.kind == style::TransformOp::Kind::Scale ? 1.0f : 0.0f);
    return op;
}

// Blends one pair of functions; false when they cannot be blended number by number. Authored
// forms must match, except that one and two argument `translate()`/`scale()` are the same function.
bool blend_op(const style::TransformOp& a, const style::TransformOp& b, double t,
              style::TransformOp& out) {
    if (a.kind != b.kind || a.form != b.form || a.kind == style::TransformOp::Kind::Matrix) {
        return false;
    }
    out = a.argc >= b.argc ? a : b;
    std::uint32_t percent = 0;
    for (std::size_t j = 0; j < argument_slots(a.kind); ++j) {
        const std::uint32_t bit = 1u << j;
        if (a.kind == style::TransformOp::Kind::Translate &&
            ((a.percent_mask ^ b.percent_mask) & bit) != 0 && a.args[j] != 0.0f &&
            b.args[j] != 0.0f) {
            return false; // px against % needs the box; a zero takes the other side's unit
        }
        percent |= (a.args[j] != 0.0f ? a.percent_mask : b.percent_mask) & bit;
        const double from = static_cast<double>(a.args[j]);
        out.args[j] = round_argument(from + (static_cast<double>(b.args[j]) - from) * t);
    }
    out.percent_mask = static_cast<decltype(out.percent_mask)>(percent);
    return true;
}

} // namespace

std::optional<style::TransformValue> interpolate_transform_typed(const style::TransformValue& from,
                                                                 const style::TransformValue& to,
                                                                 double t) {
    if (from.count > kMaxFunctions || to.count > kMaxFunctions) {
        return std::nullopt;
    }
    style::TransformValue out;
    out.count = std::max(from.count, to.count);
    for (std::size_t i = 0; i < out.count; ++i) {
        const style::TransformOp a = i < from.count ? from.ops[i] : identity_of(to.ops[i]);
        const style::TransformOp b = i < to.count ? to.ops[i] : identity_of(from.ops[i]);
        if (!blend_op(a, b, t, out.ops[i])) {
            return std::nullopt;
        }
    }
    return out;
}

namespace {

template<typename T> using Parse = std::optional<T> (*)(std::string_view);

std::optional<style::TranslateValue> parse_translate(std::string_view text) {
    return style::parse_translate_value(text, false);
}

// One endpoint: the parsed aggregate the runtime normalized at start, or the identity for `none`.
// Declarations nobody normalized (a direct `sample_keyframes` call) are parsed.
template<typename T>
std::optional<T> endpoint(const style::Declaration& declaration, style::AggregateKind kind,
                          Parse<T> parse) {
    const style::ComputedValue& typed = declaration.typed;
    if (typed.tag == style::ValueTag::InlineRef) {
        const auto& entry = style::inline_typed_tables().aggregates.at(typed.payload);
        const T* const value = entry.kind == kind ? std::get_if<T>(&entry.value) : nullptr;
        return value != nullptr ? std::optional<T>(*value) : std::nullopt;
    }
    if (declaration.value == "none") {
        return T{};
    }
    return typed.tag == style::ValueTag::None ? parse(declaration.value) : std::nullopt;
}

float mix(float a, float b, double t) {
    return round_argument(a + (static_cast<double>(b) - a) * t);
}

bool blend(const style::TranslateValue& a, const style::TranslateValue& b, double t,
           style::TranslateValue& out) {
    if ((a.x_percent != b.x_percent && a.x != 0.0f && b.x != 0.0f) ||
        (a.y_percent != b.y_percent && a.y != 0.0f && b.y != 0.0f)) {
        return false;
    }
    out = {mix(a.x, b.x, t), mix(a.y, b.y, t), a.x != 0.0f ? a.x_percent : b.x_percent,
           a.y != 0.0f ? a.y_percent : b.y_percent};
    return true;
}

bool blend(const style::RotateValue& a, const style::RotateValue& b, double t,
           style::RotateValue& out) {
    out = {mix(a.radians, b.radians, t)};
    return true;
}

bool blend(const style::ScaleValue& a, const style::ScaleValue& b, double t,
           style::ScaleValue& out) {
    out = {mix(a.x, b.x, t), mix(a.y, b.y, t)};
    return true;
}

void print(std::string& out, const style::TranslateValue& value) {
    append_number(out, value.x);
    out += value.x_percent ? "% " : "px ";
    append_number(out, value.y);
    out += value.y_percent ? "%" : "px";
}

void print(std::string& out, const style::RotateValue& value) {
    append_number(out, value.radians);
    out += "rad";
}

void print(std::string& out, const style::ScaleValue& value) {
    append_number(out, value.x);
    out += ' ';
    append_number(out, value.y);
}

template<typename T>
bool blend_longhand(style::Declaration& sampled, const style::Declaration& from,
                    const style::Declaration& to, double t, style::AggregateKind kind,
                    Parse<T> parse, std::optional<T>* out) {
    const std::optional<T> a = endpoint(from, kind, parse);
    const std::optional<T> b = endpoint(to, kind, parse);
    if (!a || !b) {
        return false;
    }
    T value;
    if (!blend(*a, *b, t, value)) {
        const style::Declaration& nearer = t < 0.5 ? from : to;
        sampled.value = nearer.value;
        sampled.typed = nearer.typed;
        value = t < 0.5 ? *a : *b;
    } else {
        sampled.value.clear();
        print(sampled.value, value);
        sampled.typed = style::ComputedValue{};
    }
    if (out != nullptr) {
        *out = value;
    }
    return true;
}

// The typed aggregate of a property, or one parse of the text the cascade left.
template<typename T>
std::optional<T> computed(const style::ComputedStyle& style, style::PropertyId id, Parse<T> parse) {
    if (const auto* aggregate = style.aggregate(id)) {
        const T* const value = std::get_if<T>(aggregate);
        return value != nullptr ? std::optional<T>(*value) : std::nullopt;
    }
    const auto text = style.find(id);
    return text != nullptr ? parse(*text) : std::nullopt;
}

std::optional<style::TransformValue> parse_list(std::string_view text) {
    return style::parse_transform_value(text, false);
}

std::optional<style::TransformOriginValue> parse_origin(std::string_view text) {
    return style::parse_transform_origin_value(text, false);
}

} // namespace

bool blend_individual_transform(style::Declaration& sampled, const style::Declaration& from,
                                const style::Declaration& to, double t,
                                style::IndividualTransformValues* out) {
    switch (style::property_id(from.property)) {
    case style::PropertyId::Translate:
        return blend_longhand<style::TranslateValue>(
            sampled, from, to, t, style::AggregateKind::Translate, &parse_translate,
            out != nullptr ? &out->translate : nullptr);
    case style::PropertyId::Rotate:
        return blend_longhand<style::RotateValue>(
            sampled, from, to, t, style::AggregateKind::Rotate, &style::parse_rotate_value,
            out != nullptr ? &out->rotate : nullptr);
    case style::PropertyId::Scale:
        return blend_longhand<style::ScaleValue>(sampled, from, to, t, style::AggregateKind::Scale,
                                                 &style::parse_scale_value,
                                                 out != nullptr ? &out->scale : nullptr);
    default:
        return false;
    }
}

void read_individual_transform(const style::Declaration& declaration,
                               style::IndividualTransformValues& out) {
    switch (style::property_id(declaration.property)) {
    case style::PropertyId::Translate:
        out.translate = parse_translate(declaration.value);
        break;
    case style::PropertyId::Rotate:
        out.rotate = style::parse_rotate_value(declaration.value);
        break;
    case style::PropertyId::Scale:
        out.scale = style::parse_scale_value(declaration.value);
        break;
    default:
        break;
    }
}

bool has_transform_values(const style::ComputedStyle& style) {
    return style.contains(style::PropertyId::Transform) ||
           style.contains(style::PropertyId::TransformOrigin) ||
           style.contains(style::PropertyId::Translate) ||
           style.contains(style::PropertyId::Rotate) || style.contains(style::PropertyId::Scale);
}

void read_transform_basis(const style::ComputedStyle& style, style::TransformBasis& out) {
    out.transform =
        computed<style::TransformValue>(style, style::PropertyId::Transform, &parse_list);
    out.origin = computed<style::TransformOriginValue>(style, style::PropertyId::TransformOrigin,
                                                       &parse_origin);
    out.translate =
        computed<style::TranslateValue>(style, style::PropertyId::Translate, &parse_translate);
    out.rotate =
        computed<style::RotateValue>(style, style::PropertyId::Rotate, &style::parse_rotate_value);
    out.scale =
        computed<style::ScaleValue>(style, style::PropertyId::Scale, &style::parse_scale_value);
}

void format_transform_typed_into(std::string& out, const style::TransformValue& value) {
    out.clear();
    if (value.count == 0) {
        out = "none";
        return;
    }
    for (std::size_t i = 0; i < value.count; ++i) {
        const style::TransformOp& op = value.ops[i];
        if (i > 0) {
            out += ' ';
        }
        out += function_name(op.kind, op.form);
        out += '(';
        std::size_t first_index = 0;
        std::size_t last_index = op.argc;
        if (op.kind == style::TransformOp::Kind::Translate ||
            op.kind == style::TransformOp::Kind::Scale ||
            op.kind == style::TransformOp::Kind::Skew) {
            if (op.form == style::TransformOp::Form::X) {
                first_index = 0;
                last_index = 1;
            } else if (op.form == style::TransformOp::Form::Y) {
                first_index = 1;
                last_index = 2;
            } else {
                first_index = 0;
                last_index = std::min<std::size_t>(op.argc, 2);
            }
        } else if (op.kind == style::TransformOp::Kind::Rotate) {
            first_index = 0;
            last_index = 1;
        } else if (op.kind == style::TransformOp::Kind::Matrix) {
            first_index = 0;
            last_index = 6;
        }
        bool first = true;
        for (std::size_t j = first_index; j < last_index; ++j) {
            if (!first) {
                out += ", ";
            }
            first = false;
            append_number(out, static_cast<double>(op.args[j]));
            if (op.kind == style::TransformOp::Kind::Translate) {
                const bool percent = (op.percent_mask & (1u << j)) != 0;
                if (percent) {
                    out += '%';
                } else if (j == 0 && op.form == style::TransformOp::Form::Y) {
                    // y-only op's argument is the second translate component.
                }
            } else if (op.kind == style::TransformOp::Kind::Rotate ||
                       op.kind == style::TransformOp::Kind::Skew) {
                out += "rad";
            }
        }
        out += ')';
    }
}

} // namespace tessera::ui::animation
