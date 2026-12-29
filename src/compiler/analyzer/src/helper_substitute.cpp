// SPDX-License-Identifier: MIT

// One call of a pure helper (ADR-128): the body is copied, the arguments are substituted for the
// parameters, and the size and height limits are checked.

#include "helper_expansion_internal.hpp"

#include <algorithm>
#include <utility>

namespace tessera::compiler::jsx::internal {
namespace {

constexpr std::string_view kSize = "TESSERA_REACT_HELPER_SIZE";

// How often each parameter is read, and every name the body's arrows bind.
void count_uses(Expr& expr, std::map<std::string, std::size_t>& uses,
                std::set<std::string>& arrow_params) {
    if (expr.kind == ExprKind::Identifier) {
        ++uses[expr.text];
    }
    if (expr.kind == ExprKind::Arrow) {
        arrow_params.insert(expr.params.begin(), expr.params.end());
    }
    for_children(expr, [&](ExprPtr& child) { count_uses(*child, uses, arrow_params); });
}

void identifiers(Expr& expr, std::set<std::string>& out) {
    if (expr.kind == ExprKind::Identifier) {
        out.insert(expr.text);
    }
    for_children(expr, [&](ExprPtr& child) { identifiers(*child, out); });
}

// Renames the body's arrow parameters an argument would otherwise be captured by.
void rename_captures(Expr& expr, const std::set<std::string>& free) {
    if (expr.kind == ExprKind::Arrow) {
        std::map<std::string, std::string> names;
        for (std::string& param : expr.params) {
            if (free.contains(param)) {
                std::string fresh = param + "_";
                while (free.contains(fresh)) {
                    fresh += "_";
                }
                names[param] = fresh;
                param = fresh;
            }
        }
        if (!names.empty()) {
            for (ExprPtr& operand : expr.operands) {
                if (operand) {
                    rename(*operand, names);
                }
            }
        }
    }
    for_children(expr, [&](ExprPtr& child) { rename_captures(*child, free); });
}

// Replaces each parameter read by a copy of its argument. The conversions the body recorded on the
// read stay outside the ones the argument already carries.
void substitute_params(ExprPtr& slot, const std::map<std::string, const Expr*>& values,
                       std::set<std::string> shadowed) {
    if (slot->kind == ExprKind::Identifier && !shadowed.contains(slot->text)) {
        const auto found = values.find(slot->text);
        if (found != values.end()) {
            ExprPtr copy = clone_expr(*found->second);
            for (HelperBoundary& boundary : slot->boundaries) {
                copy->boundaries.push_back(std::move(boundary));
            }
            slot = std::move(copy);
        }
        return;
    }
    if (slot->kind == ExprKind::Arrow) {
        shadowed.insert(slot->params.begin(), slot->params.end());
    }
    for_children(*slot, [&](ExprPtr& child) { substitute_params(child, values, shadowed); });
}

} // namespace

void move_to(Expr& expr, Span span) {
    expr.span = span;
    for_children(expr, [&](ExprPtr& child) { move_to(*child, span); });
}

std::size_t measure(Expr& expr) {
    std::size_t nodes = 1;
    std::uint32_t tallest = 0;
    for_children(expr, [&](ExprPtr& child) {
        nodes += measure(*child);
        tallest = std::max(tallest, child->height);
    });
    expr.height = tallest + 1;
    return nodes;
}

ExprPtr HelperPass::instantiate(const HelperTemplate& helper, std::vector<ExprPtr> arguments,
                                Span call, bool cross_file) {
    ExprPtr body = clone_expr(*helper.body);
    if (cross_file) {
        // The body's offsets are of another file; the importer's source map cannot resolve them.
        move_to(*body, call);
    }
    std::map<std::string, std::size_t> uses;
    std::set<std::string> arrow_params;
    count_uses(*body, uses, arrow_params);
    // The size is known before anything is copied, so a body that doubles its argument per call
    // cannot run the compiler out of memory.
    std::size_t total = helper.nodes;
    std::map<std::string, const Expr*> values;
    std::set<std::string> free;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::size_t size = measure(*arguments[i]);
        const std::size_t count = uses.contains(helper.params[i]) ? uses[helper.params[i]] : 0;
        total += count * (size > 0 ? size - 1 : 0);
        if (!arrow_params.empty()) {
            identifiers(*arguments[i], free);
        }
        arguments[i]->boundaries.push_back(
            HelperBoundary{clone_type(*helper.param_types[i]),
                           "argument `" + helper.params[i] + "` of helper `" + helper.name + "`"});
        values[helper.params[i]] = arguments[i].get();
    }
    if (total > kMaxHelperNodes) {
        report(kSize,
               "this call of `" + helper.name + "` expands to " + std::to_string(total) +
                   " expression nodes, more than " + std::to_string(kMaxHelperNodes),
               call, "bind the argument to a `const` first, or split the helper");
        return nullptr;
    }
    if (!charge(total, call)) {
        return nullptr;
    }
    if (!free.empty()) {
        rename_captures(*body, free);
    }
    substitute_params(body, values, {});
    measure(*body);
    if (body->height > kMaxHelperHeight) {
        report(kSize,
               "this call of `" + helper.name + "` nests deeper than " +
                   std::to_string(kMaxHelperHeight) + " levels",
               call, "bind an inner call to a `const` first");
        return nullptr;
    }
    return body;
}

} // namespace tessera::compiler::jsx::internal
