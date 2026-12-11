// SPDX-License-Identifier: MIT

// ADR-134: literal reads and C++ literal spellings shared by the `<FlowFigure>` codegen emitter.
// Every prop of a flow figure is a literal, so these are the only value forms the emitter needs.

#pragma once

#include "codegen_internal.hpp"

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

} // namespace tessera::compiler::codegen::internal::flow_detail
