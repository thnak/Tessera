// SPDX-License-Identifier: MIT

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

bool interpolate_individual_transform_into(std::string& out, std::string_view property,
                                           std::string_view from, std::string_view to, double t) {
    const auto blend = [t](float a, float b) {
        return static_cast<double>(round_argument(a + (static_cast<double>(b) - a) * t));
    };
    // `none` leaves the identity in place.
    const auto read = [](auto parse, std::string_view text, auto& value) {
        if (text == "none") {
            return true;
        }
        const auto parsed = parse(text);
        if (parsed) {
            value = *parsed;
        }
        return parsed.has_value();
    };
    if (property == "translate") {
        const auto parse = [](std::string_view text) { return style::parse_translate_value(text); };
        style::TranslateValue a;
        style::TranslateValue b;
        if (!read(parse, from, a) || !read(parse, to, b) ||
            (a.x_percent != b.x_percent && a.x != 0.0f && b.x != 0.0f) ||
            (a.y_percent != b.y_percent && a.y != 0.0f && b.y != 0.0f)) {
            return false;
        }
        out.clear();
        append_number(out, blend(a.x, b.x));
        out += (a.x != 0.0f ? a.x_percent : b.x_percent) ? "% " : "px ";
        append_number(out, blend(a.y, b.y));
        out += (a.y != 0.0f ? a.y_percent : b.y_percent) ? "%" : "px";
        return true;
    }
    if (property == "scale") {
        style::ScaleValue a;
        style::ScaleValue b;
        if (!read(style::parse_scale_value, from, a) || !read(style::parse_scale_value, to, b)) {
            return false;
        }
        out.clear();
        append_number(out, blend(a.x, b.x));
        out += ' ';
        append_number(out, blend(a.y, b.y));
        return true;
    }
    if (property == "rotate") {
        style::RotateValue a;
        style::RotateValue b;
        if (!read(style::parse_rotate_value, from, a) || !read(style::parse_rotate_value, to, b)) {
            return false;
        }
        out.clear();
        append_number(out, blend(a.radians, b.radians));
        out += "rad";
        return true;
    }
    return false;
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
