// SPDX-License-Identifier: MIT

// Issue #1196: lowering a handler written inside a `.map` list template. The loop item and index
// resolve like handler parameters, and the names the actions actually read are returned so the
// caller can record them on the handler (`ir::Handler::captures`). Split out of
// `handler_actions.cpp`, which sits at the 500-line limit.

#include "hook_lowering_internal.hpp"

#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering {

namespace {

bool reads_name(const ir::Expr* expr, std::string_view name) {
    if (expr == nullptr) {
        return false;
    }
    if (expr->kind == ir::ExprKind::Ref) {
        const std::string_view id = expr->id;
        const std::size_t dot = id.find('.');
        if ((dot == std::string_view::npos ? id : id.substr(0, dot)) == name) {
            return true;
        }
    }
    for (const ir::ExprPtr& operand : expr->operands) {
        if (reads_name(operand.get(), name)) {
            return true;
        }
    }
    for (const ir::RecordField& field : expr->fields) {
        if (reads_name(field.value.get(), name)) {
            return true;
        }
    }
    for (const ir::TemplatePart& part : expr->parts) {
        if (reads_name(part.expr.get(), name)) {
            return true;
        }
    }
    return false;
}

bool actions_read_name(std::span<const ir::Action> actions, std::string_view name) {
    for (const ir::Action& action : actions) {
        if (reads_name(action.value.get(), name) || reads_name(action.guard.get(), name) ||
            actions_read_name(action.then_actions, name) ||
            actions_read_name(action.else_actions, name) ||
            actions_read_name(action.catch_actions, name) ||
            actions_read_name(action.finally_actions, name)) {
            return true;
        }
        for (const ir::ExprPtr& arg : action.args) {
            if (reads_name(arg.get(), name)) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

HandlerActionsResult lower_handler_actions(const jsx::Expr& arrow,
                                           const HookLoweringContext& context,
                                           std::span<const std::string> loop_locals,
                                           std::vector<std::string>* captures,
                                           std::span<const ir::Param> params) {
    internal::HookState state{context, std::nullopt};
    state.handler_params = params;
    for (const std::string& local : loop_locals) {
        // An arrow parameter of the same spelling shadows the loop name, so it reads nothing.
        const bool param_shadows =
            std::find(arrow.params.begin(), arrow.params.end(), local) != arrow.params.end();
        const bool pattern_shadows = std::any_of(
            arrow.param_bindings.begin(), arrow.param_bindings.end(),
            [&](const jsx::ParamPatternBinding& binding) { return binding.local == local; });
        if (!param_shadows && !pattern_shadows) {
            state.loop_locals.push_back(local);
        }
    }
    std::vector<ir::Action> actions = internal::lower_actions(state, arrow);
    if (state.error) {
        return std::unexpected(HookLoweringErrors{std::move(*state.error)});
    }
    if (captures != nullptr) {
        captures->clear();
        for (const std::string& local : state.loop_locals) {
            if (actions_read_name(actions, local)) {
                captures->push_back(local);
            }
        }
    }
    return actions;
}

namespace internal {

bool bind_handler_parameters([[maybe_unused]] HookState& state, const jsx::Expr& arrow,
                             ComponentNames& names) {
    for (const jsx::ParamPatternBinding& binding : arrow.param_bindings) {
        if (binding.path.empty()) {
            names.add_local(binding.local);
            continue;
        }
        const std::string base = "@p" + std::to_string(binding.param);
        const bool indexed =
            std::any_of(binding.path.begin(), binding.path.end(),
                        [](const jsx::PatternStep& step) { return step.is_index; });
        if (indexed) {
            // ADR-140 section 3.3 (#1798): an array pattern has no dotted id, so each local reads
            // an `indexGet` chain over the hidden action-local instead.
            std::vector<PatternAccessStep> path;
            path.reserve(binding.path.size());
            for (const jsx::PatternStep& step : binding.path) {
                path.push_back(PatternAccessStep{step.is_index, step.index, step.field});
            }
            names.add_index_pattern_alias(binding.local, base, std::move(path));
            continue;
        }
        std::string id = base;
        for (const jsx::PatternStep& step : binding.path) {
            id += '.';
            id += step.field;
        }
        names.add_pattern_alias(binding.local, id);
    }
    return true;
}

} // namespace internal

} // namespace tessera::compiler::lowering
