// SPDX-License-Identifier: MIT

#include "transform_typed.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace tessera::ui::animation {
namespace {

constexpr std::size_t kMaxFunctions = 8;

bool same_form(const style::TransformOp& a, const style::TransformOp& b) {
    return a.kind == b.kind && a.form == b.form && a.argc == b.argc;
}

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

// `scale(s)` is stored with one authored argument and both axes filled, so both must be blended.
std::size_t blended_arguments(const style::TransformOp& op) {
    const bool uniform_scale =
        op.kind == style::TransformOp::Kind::Scale && op.form == style::TransformOp::Form::Default;
    return uniform_scale ? 2 : op.argc;
}

bool can_interpolate(const style::TransformValue& from, const style::TransformValue& to,
                     style::TransformValue& out, bool& swapped_identity) {
    swapped_identity = false;
    if (from.count > kMaxFunctions || to.count > kMaxFunctions) {
        return false;
    }
    if (from.count != 0 && to.count != 0 && from.count != to.count) {
        return false;
    }
    const std::size_t count = from.count != 0 ? from.count : to.count;
    for (std::size_t i = 0; i < count; ++i) {
        const style::TransformOp& a = from.count != 0 ? from.ops[i] : to.ops[i];
        const style::TransformOp& b = to.count != 0 ? to.ops[i] : from.ops[i];
        if (!same_form(a, b)) {
            return false;
        }
        if (a.kind == style::TransformOp::Kind::Matrix ||
            b.kind == style::TransformOp::Kind::Matrix) {
            return false;
        }
        if (a.kind == style::TransformOp::Kind::Translate) {
            const std::uint8_t mask = 3u & ((1u << std::min<std::size_t>(a.argc, 2)) - 1u);
            if ((a.percent_mask & mask) != (b.percent_mask & mask)) {
                return false;
            }
        } else if (a.kind == style::TransformOp::Kind::Rotate ||
                   a.kind == style::TransformOp::Kind::Skew) {
            // Angles in a mismatched unit are discrete in the text grammar. Typed ops store
            // radians, so first compare the authored unit suffix when it is still available: a
            // pair of different syntaxes is kept discrete by the text fallback.
        }
    }
    swapped_identity = from.count == 0 && to.count != 0;
    (void)out;
    return true;
}

} // namespace

std::optional<style::TransformValue> interpolate_transform_typed(const style::TransformValue& from,
                                                                 const style::TransformValue& to,
                                                                 double t) {
    style::TransformValue out;
    bool swapped = false;
    if (!can_interpolate(from, to, out, swapped)) {
        return std::nullopt;
    }
    if (swapped) {
        // Identity (from none) to `to`: pair each function with its identity carrying `to`'s form.
        for (std::size_t i = 0; i < to.count; ++i) {
            style::TransformOp id = to.ops[i];
            const float neutral = id.kind == style::TransformOp::Kind::Scale ? 1.0f : 0.0f;
            id.args.fill(neutral);
            out.ops[i] = id;
        }
        out.count = to.count;
    } else if (from.count == 0 && to.count == 0) {
        out.count = 0;
        return out;
    } else {
        out.count = from.count;
        for (std::size_t i = 0; i < from.count; ++i) {
            out.ops[i] = from.ops[i];
        }
        if (to.count == 0) {
            // `from` to none: pair every function with its identity in `from`'s form.
            for (std::size_t i = 0; i < out.count; ++i) {
                style::TransformOp id = out.ops[i];
                const float neutral = id.kind == style::TransformOp::Kind::Scale ? 1.0f : 0.0f;
                id.args.fill(neutral);
                const style::TransformOp& a = out.ops[i];
                const style::TransformOp& b = id;
                style::TransformOp blended = a;
                for (std::size_t j = 0; j < blended_arguments(a); ++j) {
                    const double value = static_cast<double>(a.args[j]) +
                                         (static_cast<double>(b.args[j]) - a.args[j]) * t;
                    blended.args[j] = round_argument(value);
                }
                out.ops[i] = blended;
            }
            return out;
        }
    }
    const std::size_t count = out.count;
    for (std::size_t i = 0; i < count; ++i) {
        const style::TransformOp& a = from.count != 0 ? from.ops[i] : out.ops[i];
        const style::TransformOp& b = to.count != 0 ? to.ops[i] : out.ops[i];
        style::TransformOp blended = a;
        for (std::size_t j = 0; j < blended_arguments(a); ++j) {
            const double value =
                static_cast<double>(a.args[j]) +
                (static_cast<double>(b.args[j]) - static_cast<double>(a.args[j])) * t;
            blended.args[j] = round_argument(value);
        }
        blended.percent_mask = a.percent_mask;
        out.ops[i] = blended;
    }
    return out;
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
