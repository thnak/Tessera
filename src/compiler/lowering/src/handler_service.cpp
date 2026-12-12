// SPDX-License-Identifier: MIT

// The service call of a handler body (ADR-050 section 3.1 item 4): `nav.push(route)` on a
// `useService` binding as a `callService` action. Split out of `handler_control.cpp`, which is
// the control-flow walk; the service-call form is one of the calls it dispatches to.

#include "handler_control_internal.hpp"

namespace tessera::compiler::lowering::internal {

// `nav.push(route)` (ADR-050 section 3.1 item 4). The analyzer already checked the method and the
// argument count against the manifest, so this turns the call into an action: the requirement's
// `svc::` id, the method name and the lowered arguments in call order. An argument is a pure
// expression like any action value, so it may read props, state and the handler's parameters.
std::optional<ir::Action> lower_service_call(HookState& state, const jsx::Expr& call,
                                             const jsx::Expr& callee, ComponentNames& names) {
    const rules::Symbol* receiver = state.context.analysis.find(callee.operands[0]->text);
    if (receiver == nullptr || receiver->kind != rules::SymbolKind::Service) {
        return std::nullopt; // not a service: the caller tries the other call forms
    }
    ir::Action action;
    action.kind = ir::ActionKind::CallService;
    action.target = "svc::" + receiver->name;
    action.method = callee.text;
    for (std::size_t index = 1; index < call.operands.size(); ++index) {
        if (!call.operands[index]) {
            fail_hook(state, "TESSERA_IR_MALFORMED", "a service call has an empty argument",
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
