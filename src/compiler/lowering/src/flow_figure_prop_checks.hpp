// SPDX-License-Identifier: MIT

// ADR-135: literal prop checks of the `<FlowFigure>` front end, split out of
// node_flow_figure.cpp so the file stays under the size limit. The element catalogs and the
// tree walk live in the .cpp; everything that only inspects one prop value lives here.

#pragma once

#include "flow_gradient_literal.hpp"
#include "flow_waypoints_literal.hpp"
#include "node_lowering_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <variant>

namespace tessera::compiler::lowering::internal {

enum class FlowPropType : std::uint8_t { Number, String, Boolean, Stops, Points };

struct FlowPropSpec {
    std::string_view name;
    FlowPropType type = FlowPropType::String;
    bool required = false;
};

// A negative literal is written `-1`: a unary minus over a number literal, folded for the check.
bool literal_number(const ir::Expr& e, double& out) {
    if (e.kind == ir::ExprKind::Unary && e.op == "-" && e.operands.size() == 1 && e.operands[0]) {
        double inner = 0.0;
        if (literal_number(*e.operands[0], inner)) {
            out = -inner;
            return true;
        }
        return false;
    }
    if (e.kind != ir::ExprKind::Literal) {
        return false;
    }
    if (const auto* i = std::get_if<std::int64_t>(&e.literal)) {
        out = static_cast<double>(*i);
        return true;
    }
    if (const auto* d = std::get_if<double>(&e.literal)) {
        out = *d;
        return true;
    }
    return false;
}

bool literal_string(const ir::Expr& e, std::string_view& out) {
    if (e.kind != ir::ExprKind::Literal) {
        return false;
    }
    const auto* text = std::get_if<std::string>(&e.literal);
    if (text == nullptr) {
        return false;
    }
    out = *text;
    return true;
}

// Literal-only, unlike Stage's numeric props: an item has no place to evaluate an expression, so a
// non-literal is the same front-end error as a mistyped literal.
bool check_prop_type(NodeState& state, const FlowPropSpec& spec, std::string_view element,
                     const ir::Expr& value, jsx::Span span) {
    const std::string where =
        "prop `" + std::string(spec.name) + "` of `<" + std::string(element) + ">`";
    switch (spec.type) {
    case FlowPropType::Number: {
        double v = 0.0;
        if (!literal_number(value, v)) {
            fail_node(state, "TESSERA_FLOWFIGURE_PROP_TYPE", where + " expects a number literal",
                      span, "a flow figure is data: props are literals, not run-time expressions");
            return false;
        }
        return true;
    }
    case FlowPropType::String: {
        std::string_view text;
        if (!literal_string(value, text)) {
            fail_node(state, "TESSERA_FLOWFIGURE_PROP_TYPE", where + " expects a string literal",
                      span, "a flow figure is data: props are literals, not run-time expressions");
            return false;
        }
        return true;
    }
    case FlowPropType::Stops: {
        std::string_view text;
        if (!literal_string(value, text)) {
            fail_node(state, "TESSERA_FLOWFIGURE_PROP_TYPE", where + " expects a string literal",
                      span, "a flow figure is data: props are literals, not run-time expressions");
            return false;
        }
        if (!parse_gradient_stops(text)) {
            fail_node(state, "TESSERA_FLOWFIGURE_BAD_VALUE",
                      where + " is a comma-separated list of `offset:#rrggbb` stops with "
                              "offsets in [0, 1]",
                      span);
            return false;
        }
        return true;
    }
    case FlowPropType::Points: {
        std::string_view text;
        if (!literal_string(value, text)) {
            fail_node(state, "TESSERA_FLOWFIGURE_PROP_TYPE", where + " expects a string literal",
                      span, "a flow figure is data: props are literals, not run-time expressions");
            return false;
        }
        if (!parse_waypoints(text)) {
            fail_node(state, "TESSERA_FLOWFIGURE_BAD_VALUE",
                      where + " is a whitespace-separated list of `x,y` points (at most 64)", span);
            return false;
        }
        return true;
    }
    case FlowPropType::Boolean:
        if (value.kind != ir::ExprKind::Literal || !std::holds_alternative<bool>(value.literal)) {
            fail_node(state, "TESSERA_FLOWFIGURE_PROP_TYPE", where + " expects true or false",
                      span);
            return false;
        }
        return true;
    }
    return true;
}

// A closed string enum (`route`, `placement`, `kind`): a literal outside the set is a front-end
// error here, so the builder never receives a value it would reject at run time.
bool check_enum(NodeState& state, std::string_view element, std::string_view name,
                const ir::Expr& value, std::span<const std::string_view> allowed, jsx::Span span) {
    std::string_view text;
    if (!literal_string(value, text)) {
        return true; // the type check already reported it
    }
    for (const std::string_view option : allowed) {
        if (text == option) {
            return true;
        }
    }
    std::string joined;
    for (const std::string_view option : allowed) {
        if (!joined.empty()) {
            joined += ", ";
        }
        joined += std::string(option);
    }
    fail_node(state, "TESSERA_FLOWFIGURE_BAD_VALUE",
              "prop `" + std::string(name) + "` of `<" + std::string(element) + ">` is " + joined,
              span);
    return false;
}

} // namespace tessera::compiler::lowering::internal
