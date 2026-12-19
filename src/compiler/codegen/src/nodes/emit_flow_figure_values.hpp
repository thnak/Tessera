// SPDX-License-Identifier: MIT

// ADR-135: literal reads and C++ literal spellings shared by the `<FlowFigure>` codegen emitter.
// Every prop of a flow figure is a literal, so these are the only value forms the emitter needs.

#pragma once

#include "core/codegen_internal.hpp"
#include "core/emit_common.hpp"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::internal::flow_detail {

inline bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_FLOWFIGURE: " + std::move(message);
    return false;
}

inline const ir::Expr* prop(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

// A literal number, with the unary minus the lowering keeps around a negative literal folded here.
inline std::optional<double> literal_number(const ir::Expr* e) {
    if (e == nullptr) {
        return std::nullopt;
    }
    if (e->kind == ir::ExprKind::Unary && e->op == "-" && e->operands.size() == 1 &&
        e->operands.front()) {
        if (const std::optional<double> inner = literal_number(e->operands.front().get())) {
            return -*inner;
        }
        return std::nullopt;
    }
    if (e->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    if (const auto* integer = std::get_if<std::int64_t>(&e->literal)) {
        return static_cast<double>(*integer);
    }
    if (const auto* number = std::get_if<double>(&e->literal)) {
        return *number;
    }
    return std::nullopt;
}

inline std::optional<std::string> literal_string(const ir::Expr* e) {
    if (e == nullptr || e->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    const auto* text = std::get_if<std::string>(&e->literal);
    if (text == nullptr) {
        return std::nullopt;
    }
    return *text;
}

// The shortest round-trip spelling of a finite number, with a decimal point so it stays a floating
// literal in every context (`1` would silently become an int in an initializer).
inline bool double_text(double value, std::string& out) {
    if (!std::isfinite(value)) {
        return false;
    }
    char buffer[64];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof buffer, value);
    if (result.ec != std::errc{}) {
        return false;
    }
    out.assign(buffer, result.ptr);
    if (out.find_first_of(".eE") == std::string::npos) {
        out += ".0";
    }
    return true;
}

// A float field (Rect, PointF): the same spelling with the `F` suffix, so a braced initializer does
// not narrow from double.
inline bool float_text(double value, std::string& out) {
    if (!double_text(value, out)) {
        return false;
    }
    out += "F";
    return true;
}

// An Extent2D field: a plain `N U` for a non-negative integral value (the authored sizes are whole
// pixels), a checked cast otherwise.
inline bool uint32_text(double value, std::string& out) {
    if (!std::isfinite(value) || value < 0.0 || value > 4294967295.0) {
        return false;
    }
    if (value == std::floor(value)) {
        out = std::to_string(static_cast<std::uint64_t>(value)) + "U";
        return true;
    }
    std::string inner;
    if (!double_text(value, inner)) {
        return false;
    }
    out = "static_cast<std::uint32_t>(" + inner + ")";
    return true;
}

namespace gradient_stops_detail {

inline std::optional<std::uint32_t> hex_byte(std::string_view text) noexcept {
    if (text.size() != 2) {
        return std::nullopt;
    }
    std::uint32_t value = 0;
    for (const char c : text) {
        value <<= 4U;
        if (c >= '0' && c <= '9') {
            value += static_cast<std::uint32_t>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            value += static_cast<std::uint32_t>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            value += static_cast<std::uint32_t>(c - 'A' + 10);
        } else {
            return std::nullopt;
        }
    }
    return value;
}

inline bool is_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

inline std::optional<double> parse_offset(std::string_view text) noexcept {
    if (text.empty() || !is_digit(text.front())) {
        return std::nullopt;
    }
    double value = 0.0;
    std::size_t i = 0;
    while (i < text.size() && is_digit(text[i])) {
        value = value * 10.0 + static_cast<double>(text[i] - '0');
        ++i;
    }
    if (i < text.size()) {
        if (text[i] != '.') {
            return std::nullopt;
        }
        ++i;
        double scale = 0.1;
        bool any = false;
        while (i < text.size() && is_digit(text[i])) {
            value += static_cast<double>(text[i] - '0') * scale;
            scale *= 0.1;
            any = true;
            ++i;
        }
        if (!any) {
            return std::nullopt;
        }
    }
    if (i != text.size()) {
        return std::nullopt;
    }
    return value;
}

inline std::string_view trim(std::string_view text) noexcept {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    return text;
}

} // namespace gradient_stops_detail

// The C++ spelling of a `stops` literal (ADR-135 slice 14), or nullopt for anything the lowering
// would have rejected. The lowering parser (flow_gradient_literal.hpp) is the same grammar: this
// copy exists because codegen is a separate target and defends the IR itself. Emits
// `std::vector<tessera::ui::figure::FlowGradientStop>{...}` in authoring order.
inline std::optional<std::string> gradient_stops_text(std::string_view text) {
    using namespace gradient_stops_detail;
    constexpr std::size_t kMaxStops = 32; // paint::kMaxDrawStops, the renderer's cap
    std::string out = "{";
    std::size_t count = 0;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t comma = text.find(',', begin);
        const std::string_view entry = trim(text.substr(
            begin, comma == std::string_view::npos ? std::string_view::npos : comma - begin));
        if (entry.empty()) {
            return std::nullopt;
        }
        const std::size_t colon = entry.find(':');
        if (colon == std::string_view::npos) {
            return std::nullopt;
        }
        const std::optional<double> offset = parse_offset(trim(entry.substr(0, colon)));
        const std::string_view color_text = trim(entry.substr(colon + 1));
        if (!offset || *offset < 0.0 || *offset > 1.0 || color_text.size() < 2 ||
            color_text.front() != '#' || (color_text.size() != 7 && color_text.size() != 9)) {
            return std::nullopt;
        }
        const std::optional<std::uint32_t> red = hex_byte(color_text.substr(1, 2));
        const std::optional<std::uint32_t> green = hex_byte(color_text.substr(3, 2));
        const std::optional<std::uint32_t> blue = hex_byte(color_text.substr(5, 2));
        std::uint32_t alpha = 255;
        if (color_text.size() == 9) {
            const std::optional<std::uint32_t> parsed_alpha = hex_byte(color_text.substr(7, 2));
            if (!parsed_alpha) {
                return std::nullopt;
            }
            alpha = *parsed_alpha;
        }
        if (!red || !green || !blue) {
            return std::nullopt;
        }
        std::string offset_text;
        std::string red_text;
        std::string green_text;
        std::string blue_text;
        std::string alpha_text;
        if (!float_text(*offset, offset_text) ||
            !float_text(static_cast<double>(*red) / 255.0, red_text) ||
            !float_text(static_cast<double>(*green) / 255.0, green_text) ||
            !float_text(static_cast<double>(*blue) / 255.0, blue_text) ||
            !float_text(static_cast<double>(alpha) / 255.0, alpha_text)) {
            return std::nullopt;
        }
        if (count > 0) {
            out += ", ";
        }
        out += "tessera::ui::figure::FlowGradientStop{.offset = " + offset_text +
               ", .color = tessera::rendering::rhi::Color{" + red_text + ", " + green_text + ", " +
               blue_text + ", " + alpha_text + "}}";
        ++count;
        if (count > kMaxStops) {
            return std::nullopt;
        }
        if (comma == std::string_view::npos) {
            break;
        }
        begin = comma + 1;
    }
    if (count == 0) {
        return std::nullopt;
    }
    out += "}";
    return out;
}

// The `FlowGradientFill` spelling for one node's gradient props (ADR-135 slice 14), or
// nullopt with `error` set. The IR is defended here, not trusted: the lowering already rejects
// these combinations, but codegen is a separate target and emits whatever IR it is handed.
// Field order follows FlowGradientFill's declaration; absent geometry emits nothing so the
// runtime defaults (angle 180, centre/radii 0.5) apply. `where` names the item for errors.
inline std::optional<std::string>
gradient_fill_text(std::string& error, const std::string& where,
                   const std::optional<std::string>& gradient,
                   const std::optional<std::string>& stops, const std::optional<double>& angle,
                   const std::optional<double>& cx, const std::optional<double>& cy,
                   const std::optional<double>& rx, const std::optional<double>& ry) {
    auto bad = [&](std::string message) {
        error = "TESSERA_CODEGEN_FLOWFIGURE: " + where + std::move(message);
        return std::optional<std::string>{};
    };
    if (!gradient && stops) {
        return bad(" prop `stops` needs a `gradient`");
    }
    if (!gradient) {
        return bad(" prop `gradient` is missing");
    }
    if (!stops) {
        return bad(" prop `stops` is missing for the node's `gradient`");
    }
    const bool radial = *gradient == "radial";
    if (*gradient != "linear" && !radial) {
        return bad(" prop `gradient` is neither `linear` nor `radial`");
    }
    if (radial && angle) {
        return bad(" prop `angle` is only for a linear gradient");
    }
    if (!radial && (cx || cy || rx || ry)) {
        return bad(" takes `cx`/`cy`/`rx`/`ry` only on a radial gradient");
    }
    const std::optional<std::string> stops_text = gradient_stops_text(*stops);
    if (!stops_text) {
        return bad(" prop `stops` is not a valid stop list");
    }
    std::string out = "tessera::ui::figure::FlowGradientFill{.shape = "
                      "tessera::ui::figure::FlowGradientShape::" +
                      std::string(radial ? "Radial" : "Linear");
    auto float_field = [&](const char* name, const std::optional<double>& value) {
        if (!value) {
            return true;
        }
        std::string text;
        if (!float_text(*value, text)) {
            return false;
        }
        out += ", ." + std::string(name) + " = " + text;
        return true;
    };
    if (!float_field("angle_degrees", angle) || !float_field("center_x", cx) ||
        !float_field("center_y", cy) || !float_field("radius_x", rx) ||
        !float_field("radius_y", ry)) {
        return bad(" has a non-finite gradient value");
    }
    out += ", .stops = " + *stops_text + "}";
    return out;
}

// The `tessera::rendering::rhi::Rect{...}` spelling of a node box (moved from the emitter so
// emit_flow_figure_emit.cpp stays under the size limit).
inline std::optional<std::string> rect_text(double x, double y, double width, double height) {
    std::string x_text;
    std::string y_text;
    std::string width_text;
    std::string height_text;
    if (!float_text(x, x_text) || !float_text(y, y_text) || !float_text(width, width_text) ||
        !float_text(height, height_text)) {
        return std::nullopt;
    }
    return "tessera::rendering::rhi::Rect{" + x_text + ", " + y_text + ", " + width_text + ", " +
           height_text + "}";
}

// Appends `.dash_on` / `.dash_off` to an edge spec under construction (ADR-135 slice 18).
// False (with `error` set) on a non-finite value; absent props append nothing (solid stroke).
inline bool append_dash_fields(std::string& spec, std::string& error, const std::string& where,
                               const std::optional<double>& dash_on,
                               const std::optional<double>& dash_off) {
    auto field = [&](const char* tsx_name, const char* name, const std::optional<double>& value) {
        if (!value) {
            return true;
        }
        std::string text;
        if (!float_text(*value, text)) {
            error = "TESSERA_CODEGEN_FLOWFIGURE: " + where + " prop `" + tsx_name +
                    "` has a non-finite value";
            return false;
        }
        spec += ", ." + std::string(name) + " = " + text;
        return true;
    };
    return field("dashOn", "dash_on", dash_on) && field("dashOff", "dash_off", dash_off);
}

namespace waypoint_text_detail {

inline bool is_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

inline bool is_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

// The same signed-decimal grammar as the lowering parser (flow_waypoints_literal.hpp): codegen
// is a separate target and defends the IR it is handed, so the grammar is duplicated on purpose.
inline std::optional<double> parse_coordinate(std::string_view text) noexcept {
    if (text.empty()) {
        return std::nullopt;
    }
    std::size_t i = 0;
    bool negative = false;
    if (text[i] == '-') {
        negative = true;
        ++i;
    }
    if (i >= text.size() || !is_digit(text[i])) {
        return std::nullopt;
    }
    double value = 0.0;
    while (i < text.size() && is_digit(text[i])) {
        value = value * 10.0 + static_cast<double>(text[i] - '0');
        ++i;
    }
    if (i < text.size()) {
        if (text[i] != '.') {
            return std::nullopt;
        }
        ++i;
        if (i >= text.size() || !is_digit(text[i])) {
            return std::nullopt;
        }
        double scale = 0.1;
        while (i < text.size() && is_digit(text[i])) {
            value += static_cast<double>(text[i] - '0') * scale;
            scale *= 0.1;
            ++i;
        }
    }
    if (i != text.size() || !std::isfinite(value)) {
        return std::nullopt;
    }
    return negative ? -value : value;
}

inline std::string_view trim(std::string_view text) noexcept {
    while (!text.empty() && is_space(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && is_space(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

} // namespace waypoint_text_detail

// The C++ spelling of a `waypoints` literal (ADR-135 slice 25) as a braced PointF list, or
// nullopt for anything the lowering would have rejected. At most 64 points, matching lowering.
inline std::optional<std::string> waypoints_text(std::string_view text) {
    using namespace waypoint_text_detail;
    constexpr std::size_t kMaxWaypoints = 64;
    std::string out = "{";
    std::size_t count = 0;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        while (begin < text.size() && is_space(text[begin])) {
            ++begin;
        }
        if (begin >= text.size()) {
            break;
        }
        std::size_t end = begin;
        while (end < text.size() && !is_space(text[end])) {
            ++end;
        }
        const std::string_view token = text.substr(begin, end - begin);
        const std::size_t comma = token.find(',');
        if (comma == std::string_view::npos ||
            token.find(',', comma + 1) != std::string_view::npos) {
            return std::nullopt;
        }
        const std::optional<double> x = parse_coordinate(trim(token.substr(0, comma)));
        const std::optional<double> y = parse_coordinate(trim(token.substr(comma + 1)));
        if (!x || !y) {
            return std::nullopt;
        }
        std::string x_text;
        std::string y_text;
        if (!float_text(*x, x_text) || !float_text(*y, y_text)) {
            return std::nullopt;
        }
        if (count > 0) {
            out += ", ";
        }
        out += "tessera::rendering::path::PointF{" + x_text + ", " + y_text + "}";
        ++count;
        if (count > kMaxWaypoints) {
            return std::nullopt;
        }
        begin = end;
    }
    if (count == 0) {
        return std::nullopt;
    }
    out += "}";
    return out;
}

} // namespace tessera::compiler::codegen::internal::flow_detail
