// SPDX-License-Identifier: MIT

// Issue #1612: lowering a call through a handler-carrying static context (`nav(href)` or
// `ctx.navigate(href)`) into a `callContext` action. Split from handler_actions.cpp at the source
// size limit.

#include "handler_control_internal.hpp"
#include "record_internal.hpp"
#include "tessera/compiler/ir/handler_type.hpp"

#include <optional>
#include <string>
#include <utility>

namespace tessera::compiler::lowering::internal {

// Issue #1612: a call through a static context carrying a handler — `nav(href)` for a direct
// handler context, or `ctx.navigate(href)` for a record member. The target names the environment
// and (for a record) the handler field; the arguments are pure expressions.
std::optional<ir::Action> lower_context_handler_call(HookState& state, const jsx::Expr& call,
                                                     const jsx::Expr& callee,
                                                     ComponentNames& names) {
    if (state.context.analyzed == nullptr) {
        return std::nullopt;
    }
    const rules::ContextUseInfo* use = nullptr;
    if (callee.kind == jsx::ExprKind::Identifier) {
        for (const rules::ContextUseInfo& candidate : state.context.analysis.context_uses) {
            if (candidate.name == callee.text) {
                use = &candidate;
                break;
            }
        }
    } else if (callee.kind == jsx::ExprKind::Member && callee.operands.size() == 1 &&
               callee.operands[0] && callee.operands[0]->kind == jsx::ExprKind::Identifier) {
        for (const rules::ContextUseInfo& candidate : state.context.analysis.context_uses) {
            if (candidate.name == callee.operands[0]->text) {
                use = &candidate;
                break;
            }
        }
    }
    if (use == nullptr) {
        return std::nullopt;
    }
    const rules::ContextInfo* declared = state.context.analyzed->find_context(use->context);
    if (declared == nullptr) {
        return std::nullopt;
    }
    std::string target = "env::" + use->name;
    std::string handler_type;
    if (callee.kind == jsx::ExprKind::Identifier) {
        if (!ir::is_handler_type(declared->ir_type)) {
            fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                      "context `" + declared->name +
                          "` holds a record; call one of its handler "
                          "fields (`" +
                          use->name + ".<handler>(...)`)",
                      call.span);
            return std::nullopt;
        }
        handler_type = declared->ir_type;
    } else {
        const std::optional<std::string_view> record_name =
            state.context.records == nullptr
                ? std::nullopt
                : record_name_of(*state.context.records, declared->ir_type);
        const ir::RecordType* record =
            record_name ? find_record(*state.context.records, *record_name) : nullptr;
        if (record == nullptr) {
            return std::nullopt;
        }
        const ir::RecordMember* member = nullptr;
        for (const ir::RecordMember& candidate : record->members) {
            if (candidate.name == callee.text) {
                member = &candidate;
                break;
            }
        }
        if (member == nullptr || !ir::is_handler_type(member->type)) {
            return std::nullopt;
        }
        handler_type = member->type;
        target += "." + member->name;
    }
    const std::optional<ir::HandlerTypeInfo> parsed = ir::parse_handler_type(handler_type);
    if (!parsed) {
        fail_hook(state, "TESSERA_IR_MALFORMED",
                  "the handler type `" + handler_type + "` of context `" + declared->name +
                      "` is malformed",
                  call.span);
        return std::nullopt;
    }
    if (call.operands.size() - 1 != parsed->params.size()) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "handler context call `" + callee.text + "` takes " +
                      std::to_string(parsed->params.size()) + " argument(s), not " +
                      std::to_string(call.operands.size() - 1),
                  call.span);
        return std::nullopt;
    }
    ir::Action action;
    action.kind = ir::ActionKind::CallContext;
    action.target = std::move(target);
    for (std::size_t i = 1; i < call.operands.size(); ++i) {
        if (!call.operands[i]) {
            fail_hook(state, "TESSERA_IR_MALFORMED", "a context handler argument is missing",
                      call.span);
            return std::nullopt;
        }
        ir::ExprPtr arg = lower_component_expression(state, *call.operands[i], names);
        if (!arg) {
            return std::nullopt;
        }
        action.args.push_back(std::move(arg));
    }
    return action;
}

} // namespace tessera::compiler::lowering::internal
