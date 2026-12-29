// SPDX-License-Identifier: MIT

// ADR-066 item 3: whether a component needs `tessera/ui/scene/list_ops.hpp`. The include is emitted
// only when one does, so a component that uses no list or string method keeps the exact bytes it
// had before the helpers existed. Split out of `emit_header.cpp` when that file reached the
// 500-line hard limit; the subject is the walk, not the header.

#include "codegen_internal.hpp"

#include <string_view>

namespace tessera::compiler::codegen::internal {
namespace {

// The pure calls that `list_ops.hpp` defines. `slice` is both a list and a string form, so it is
// listed once.
constexpr std::string_view kListOps[] = {"trim", "toUpperCase", "toLowerCase", "startsWith",
                                         "endsWith", "includes", "slice", "toFixed", "unique",
                                         // Issue #1625: `compare(a, b)` is `compare_values`.
                                         "compare",
                                         // Issue #1250: `length` emits
                                         // `tessera::ui::length_of` from the same header.
                                         "length",
                                         // Issue #803: the strict parses emit
                                         // `tessera::ui::parse_number_or` from the same header.
                                         "parseIntOr", "parseFloatOr",
                                         // ADR-111 item 4: `map<string,V>` lives in
                                         // `string_map.hpp`, which `list_ops.hpp` includes.
                                         "mapOf", "mapGet", "mapHas", "mapSet", "mapDelete",
                                         "mapKeys", "mapValues",
                                         // Issue #1884: list extrema (`Math.max(...list)`) and
                                         // `/pattern/.test(text)`.
                                         "maxOf", "minOf", "regexTest",
                                         // `color_ops.hpp`, which `list_ops.hpp` includes.
                                         "hexToHsv", "hsvToHex",
                                         // `qrPath(value, level)` is `tessera::ui::qr_path`.
                                         "qrPath"};

bool uses_list_ops(const ir::Expr& expr);
bool uses_list_ops_in(const ir::Expr* expr);

// An action list, including the branches of an `if`, a loop body and service arguments.
bool uses_list_ops_actions(const std::vector<ir::Action>& actions) {
    for (const ir::Action& action : actions) {
        bool found = uses_list_ops_in(action.value.get()) || uses_list_ops_in(action.guard.get()) ||
                     uses_list_ops_actions(action.then_actions) ||
                     uses_list_ops_actions(action.else_actions);
        for (const ir::ExprPtr& arg : action.args) {
            found = found || uses_list_ops_in(arg.get());
        }
        if (found) {
            return true;
        }
    }
    return false;
}

bool uses_list_ops_in(const ir::Expr* expr) {
    return expr != nullptr && uses_list_ops(*expr);
}

bool uses_list_ops(const ir::Expr& expr) {
    if (expr.kind == ir::ExprKind::ListFilter || expr.kind == ir::ExprKind::ListSlice ||
        expr.kind == ir::ExprKind::ListConcat || expr.kind == ir::ExprKind::ListSort ||
        expr.kind == ir::ExprKind::ListIndex || expr.kind == ir::ExprKind::ListMap ||
        expr.kind == ir::ExprKind::ListReduce || expr.kind == ir::ExprKind::ListFindIndex) {
        return true;
    }
    if (expr.kind == ir::ExprKind::Call) {
        for (const std::string_view name : kListOps) {
            if (expr.id == name) {
                return true;
            }
        }
    }
    for (const ir::ExprPtr& operand : expr.operands) {
        if (uses_list_ops_in(operand.get())) {
            return true;
        }
    }
    for (const ir::RecordField& field : expr.fields) {
        if (uses_list_ops_in(field.value.get())) {
            return true;
        }
    }
    for (const ir::TemplatePart& part : expr.parts) {
        if (uses_list_ops_in(part.expr.get())) {
            return true;
        }
    }
    return false;
}

bool uses_list_ops(const ir::Node& node) {
    if (uses_list_ops_in(node.text.get()) || uses_list_ops_in(node.key.get()) ||
        uses_list_ops_in(node.condition.get())) {
        return true;
    }
    for (const auto& [name, value] : node.props) {
        if (uses_list_ops_in(value.get())) {
            return true;
        }
    }
    for (const auto& [name, value] : node.style) {
        if (uses_list_ops_in(value.get())) {
            return true;
        }
    }
    if (node.loop && uses_list_ops_in(node.loop->source.get())) {
        return true;
    }
    for (const ir::Node& child : node.children) {
        if (uses_list_ops(child)) {
            return true;
        }
    }
    return node.fallback != nullptr && uses_list_ops(*node.fallback);
}

} // namespace

bool uses_list_ops(const ir::Component& component) {
    // A map-typed cell or prop names `tessera::ui::StringMap` even when nothing reads it.
    for (const ir::Prop& prop : component.props) {
        if (prop.type.rfind("map<string,", 0) == 0) {
            return true;
        }
    }
    for (const ir::State& state : component.state) {
        if (state.type.rfind("map<string,", 0) == 0 || uses_list_ops_in(state.initial.get())) {
            return true;
        }
    }
    for (const ir::AnimatedValue& value : component.animated_values) {
        if (uses_list_ops_in(value.initial.get())) {
            return true;
        }
    }
    for (const ir::Handler& handler : component.handlers) {
        if (uses_list_ops_actions(handler.actions)) {
            return true;
        }
    }
    return uses_list_ops(component.root);
}

} // namespace tessera::compiler::codegen::internal
