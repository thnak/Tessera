// SPDX-License-Identifier: MIT
//
// Typed `clip-path` interpolation (ADR-085 slice 7). The shape grammar is the style library's
// `parse_clip_path_value`; this file blends the parsed components and formats the result. The
// text entry points parse once and delegate, keeping untyped holes working without a second
// grammar.

#include "clip_path_interpolation.hpp"
#include "tessera/ui/style/values/clip_path_parse.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace tessera::ui::animation {
namespace {

// Keeps the text interpolator's precision contract: every blended component is written with
// `%.4f`, so the value a text consumer parses matches the typed result bit for bit.
float round_argument(double value) {
    if (std::abs(value) < 0.00005) {
        return 0.0f;
    }
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", value);
    return std::strtof(buffer, nullptr);
}

bool blend(const style::ClipPathLength& from, const style::ClipPathLength& to, double t,
           style::ClipPathLength& out) {
    bool percent = from.percent;
    if (from.percent != to.percent) {
        if (from.value == 0.0f) {
            percent = to.percent;
        } else if (to.value != 0.0f) {
            return false;
        }
    }
    out.percent = percent;
    out.value = round_argument(from.value + (to.value - from.value) * t);
    return true;
}

void format_length_into(std::string& out, const style::ClipPathLength& length) {
    float value = length.value;
    if (std::abs(value) < 0.00005f) {
        value = 0.0f;
    }
    char buffer[48] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", static_cast<double>(value));
    std::string text(buffer);
    while (!text.empty() && text.back() == '0') {
        text.pop_back();
    }
    if (!text.empty() && text.back() == '.') {
        text.pop_back();
    }
    if (text.empty()) {
        text = "0";
    }
    out.assign(text);
    out += length.percent ? "%" : "px";
}

void append_join(std::string& text, const style::ClipPathValue& value, std::size_t first,
                 std::size_t count) {
    std::string formatted;
    for (std::size_t index = 0; index < count; ++index) {
        if (index != 0) {
            text += ' ';
        }
        format_length_into(formatted, value.lengths[first + index]);
        text += formatted;
    }
}

void append_vertex(std::string& text, const style::ClipPathValue& value, std::size_t index) {
    std::string formatted;
    format_length_into(formatted, value.vertex(index));
    text += formatted;
}

} // namespace

std::optional<style::ClipPathValue> interpolate_clip_path_typed(const style::ClipPathValue& from,
                                                                const style::ClipPathValue& to,
                                                                double t) {
    if (!std::isfinite(t) || !style::clip_path_value_interpolable(from) ||
        !style::clip_path_value_interpolable(to)) {
        return std::nullopt;
    }
    if (from.kind != to.kind || from.even_odd != to.even_odd) {
        return std::nullopt;
    }
    style::ClipPathValue result;
    result.kind = from.kind;
    result.even_odd = from.even_odd;
    result.rounded = from.rounded || to.rounded;
    switch (result.kind) {
    case style::ClipPathValue::Kind::None:
        return std::nullopt;
    case style::ClipPathValue::Kind::Inset: {
        for (std::size_t index = 0; index < 8; ++index) {
            if (!blend(from.lengths[index], to.lengths[index], t, result.lengths[index])) {
                return std::nullopt;
            }
        }
        for (std::size_t index = 4; index < 8; ++index) {
            result.lengths[index].value = std::max(result.lengths[index].value, 0.0f);
        }
        return result;
    }
    case style::ClipPathValue::Kind::Circle: {
        for (std::size_t index = 0; index < 3; ++index) {
            if (!blend(from.lengths[index], to.lengths[index], t, result.lengths[index])) {
                return std::nullopt;
            }
        }
        result.lengths[0].value = std::max(result.lengths[0].value, 0.0f);
        return result;
    }
    case style::ClipPathValue::Kind::Ellipse: {
        for (std::size_t index = 0; index < 4; ++index) {
            if (!blend(from.lengths[index], to.lengths[index], t, result.lengths[index])) {
                return std::nullopt;
            }
        }
        result.lengths[0].value = std::max(result.lengths[0].value, 0.0f);
        result.lengths[1].value = std::max(result.lengths[1].value, 0.0f);
        return result;
    }
    case style::ClipPathValue::Kind::Polygon: {
        if (from.vertex_count != to.vertex_count) {
            return std::nullopt;
        }
        result.vertex_count = from.vertex_count;
        for (std::size_t index = 0; index < from.vertex_count; ++index) {
            style::ClipPathLength length;
            if (!blend(from.vertex(index), to.vertex(index), t, length)) {
                return std::nullopt;
            }
            result.polygon[index] = length.value;
            result.polygon_percent.set(index, length.percent);
        }
        return result;
    }
    }
    return std::nullopt;
}

void format_clip_path_typed_into(std::string& out, const style::ClipPathValue& value) {
    out.clear();
    switch (value.kind) {
    case style::ClipPathValue::Kind::None:
        out = "none";
        return;
    case style::ClipPathValue::Kind::Inset:
        out = "inset(";
        append_join(out, value, 0, 4);
        if (value.rounded) {
            out += " round ";
            append_join(out, value, 4, 4);
        }
        out += ')';
        return;
    case style::ClipPathValue::Kind::Circle: {
        std::string radius;
        format_length_into(radius, value.lengths[0]);
        out = "circle(" + radius + " at ";
        append_join(out, value, 1, 2);
        out += ')';
        return;
    }
    case style::ClipPathValue::Kind::Ellipse:
        out = "ellipse(";
        append_join(out, value, 0, 2);
        out += " at ";
        append_join(out, value, 2, 2);
        out += ')';
        return;
    case style::ClipPathValue::Kind::Polygon: {
        out = value.even_odd ? "polygon(evenodd, " : "polygon(";
        for (std::size_t index = 0; index + 1 < value.vertex_count; index += 2) {
            if (index != 0) {
                out += ", ";
            }
            append_vertex(out, value, index);
            out += ' ';
            append_vertex(out, value, index + 1);
        }
        out += ')';
        return;
    }
    }
}

bool interpolate_clip_path_into(std::string& out, std::string_view from, std::string_view to,
                                double t) {
    const style::ClipPathValueResult lhs = style::parse_clip_path_value(from);
    const style::ClipPathValueResult rhs = style::parse_clip_path_value(to);
    if (lhs.invalid || lhs.unsupported || rhs.invalid || rhs.unsupported) {
        return false;
    }
    const std::optional<style::ClipPathValue> mixed =
        interpolate_clip_path_typed(lhs.value, rhs.value, t);
    if (!mixed) {
        return false;
    }
    format_clip_path_typed_into(out, *mixed);
    return true;
}

std::optional<std::string> interpolate_clip_path(std::string_view from, std::string_view to,
                                                 double t) {
    std::string result;
    if (!interpolate_clip_path_into(result, from, to, t)) {
        return std::nullopt;
    }
    return result;
}

} // namespace tessera::ui::animation
