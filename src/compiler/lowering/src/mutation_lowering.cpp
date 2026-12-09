// SPDX-License-Identifier: MIT

// `useMutation` (ADR-115, issue #1525). The analyzer recorded the accepted form and resolved the
// service and method; this turns it into the IR `mutations[]` entry plus the three state cells its
// reads resolve to (`save.isPending`, `save.isError`, `save.error`), and lowers `save.mutate(...)`
// to a `mutate` action. The `onSuccess`/`onError` arrows are lowered after the body pass, like an
// effect body, so their `handler::N` follows every declared handler.

#include "expression_lowering_internal.hpp"
#include "handler_control_internal.hpp"
#include "hook_lowering_internal.hpp"
#include "tessera/compiler/lowering/source_span.hpp"
#include "tessera/compiler/rules/analyze.hpp"

#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

const rules::MutationInfo* find_info(const rules::ComponentAnalysis& analysis,
                                     const std::string& name) {
    for (const rules::MutationInfo& candidate : analysis.mutations) {
        if (candidate.name == name) {
            return &candidate;
        }
    }
    return nullptr;
}

void add_state_cell(LoweredHooks& out, const std::string& name, std::string type,
                    ir::LiteralValue initial) {
    ir::State cell;
    cell.id = "state::" + name;
    cell.name = name;
    cell.type = std::move(type);
    cell.initial = ir::make_literal(std::move(initial));
    out.state.push_back(std::move(cell));
}

} // namespace

void lower_mutation_hook(HookState& state, std::size_t index, LoweredHooks& out) {
    const HookLoweringContext& context = state.context;
    const jsx::Statement& statement = context.component.body[index];
    const rules::MutationInfo* info = nullptr;
    for (const rules::MutationInfo& candidate : context.analysis.mutations) {
        if (candidate.statement == index) {
            info = &candidate;
            break;
        }
    }
    if (info == nullptr) {
        fail_hook(state, "TESSERA_IR_MALFORMED",
                  "the analysis did not classify this `useMutation` call", statement.span);
        return;
    }
    const std::string stem = "mut_" + info->name;
    ir::Mutation mutation;
    mutation.id = "mut::" + info->name;
    mutation.service = "svc::" + info->service_binding;
    mutation.method = info->method;
    for (const auto& param : info->params) {
        mutation.params.push_back(param.first);
    }
    mutation.pending_state = "state::" + stem + "_pending";
    mutation.failed_state = "state::" + stem + "_failed";
    mutation.error_state = "state::" + stem + "_error";
    for (const std::string& resource : info->invalidates) {
        mutation.invalidates.push_back("res::" + resource);
    }
    mutation.source = to_source_span(context.source_map, statement.span, context.file);
    add_state_cell(out, stem + "_pending", "bool", false);
    add_state_cell(out, stem + "_failed", "bool", false);
    add_state_cell(out, stem + "_error", "string", std::string());
    state.pending_mutations.push_back(
        PendingMutation{out.mutations.size(), info->on_success, info->on_error});
    out.mutations.push_back(std::move(mutation));
}

void lower_pending_mutations(HookState& state, LoweredHooks& out) {
    for (const PendingMutation& pending : state.pending_mutations) {
        for (const bool success : {true, false}) {
            const jsx::Expr* arrow = success ? pending.on_success : pending.on_error;
            if (arrow == nullptr) {
                continue;
            }
            std::vector<ir::Action> actions = lower_actions(state, *arrow);
            if (state.error) {
                return;
            }
            if (const std::optional<jsx::Diagnostic> violation =
                    check_callback_calls(state.context, {}, actions, arrow->span)) {
                state.error = violation;
                return;
            }
            std::string handler = out.add_handler(
                {}, std::move(actions),
                to_source_span(state.context.source_map, arrow->span, state.context.file));
            (success ? out.mutations[pending.mutation].on_success
                     : out.mutations[pending.mutation].on_error) = std::move(handler);
        }
    }
    state.pending_mutations.clear();
}

std::optional<ir::Action> lower_mutate_call(HookState& state, const jsx::Expr& call,
                                            const jsx::Expr& callee, ComponentNames& names) {
    if (callee.text != "mutate") {
        return std::nullopt;
    }
    const rules::Symbol* receiver = state.context.analysis.find(callee.operands[0]->text);
    if (receiver == nullptr || receiver->kind != rules::SymbolKind::Mutation) {
        return std::nullopt; // not a mutation: the caller tries the other call forms
    }
    const rules::MutationInfo* info = find_info(state.context.analysis, receiver->name);
    if (info == nullptr || call.operands.size() - 1 != info->params.size()) {
        fail_hook(state, "TESSERA_REACT_SERVICE_METHOD",
                  "`" + receiver->name + ".mutate` takes the arguments of `" +
                      (info != nullptr ? info->method : receiver->name) + "`",
                  call.span);
        return std::nullopt;
    }
    ir::Action action;
    action.kind = ir::ActionKind::Mutate;
    action.target = "mut::" + receiver->name;
    for (std::size_t index = 1; index < call.operands.size(); ++index) {
        if (!call.operands[index]) {
            fail_hook(state, "TESSERA_IR_MALFORMED", "a mutate call has an empty argument",
                      call.span);
            return std::nullopt;
        }
        ir::ExprPtr argument = lower_component_expression(state, *call.operands[index], names);
        if (!argument) {
            return std::nullopt;
        }
        action.args.push_back(std::move(argument));
    }
    return action;
}

} // namespace tessera::compiler::lowering::internal
