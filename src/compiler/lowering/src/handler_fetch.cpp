// SPDX-License-Identifier: MIT

// The first step of a `fetch` chain (ADR-075, issue #1525): the request and the typed read of its
// body as one `Await` action. The accepted form was checked by the rules pass
// (rules/fetch_chain.cpp); this only turns it into IR.

#include "handler_control_internal.hpp"
#include "hook_lowering_internal.hpp"

#include <optional>
#include <string>
#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

bool append(HookState& state, const jsx::Expr& expr, ComponentNames& names,
            std::vector<ir::ExprPtr>& out) {
    ir::ExprPtr lowered = lower_component_expression(state, expr, names);
    if (!lowered) {
        return false;
    }
    out.push_back(std::move(lowered));
    return true;
}

// The URL as literal, substitution, ..., literal, so the generated code encodes each substitution.
bool lower_url(HookState& state, const jsx::Expr& url, ComponentNames& names,
               std::vector<ir::ExprPtr>& out) {
    if (url.kind != jsx::ExprKind::Template) {
        out.push_back(ir::make_literal(url.text));
        return true;
    }
    for (std::size_t i = 0; i < url.template_strings.size(); ++i) {
        out.push_back(ir::make_literal(url.template_strings[i]));
        if (i < url.operands.size() && !append(state, *url.operands[i], names, out)) {
            return false;
        }
    }
    return true;
}

} // namespace

bool is_fetch_start(HookState& state, const jsx::Expr& expr) {
    return expr.kind == jsx::ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
           expr.operands[0]->kind == jsx::ExprKind::Identifier &&
           expr.operands[0]->text == "fetch" && state.context.analysis.find("fetch") == nullptr;
}

std::optional<ir::Action> lower_fetch_step(HookState& state, const jsx::Expr& call,
                                           const jsx::Expr& read, ComponentNames& names) {
    ir::Action action;
    action.kind = ir::ActionKind::Await;
    action.method = "fetch";
    action.target = "svc::tessera_fetch_host";
    action.callee = "GET";
    const jsx::Expr& body_read = *read.operands[0];
    action.item = body_read.operands[0]->text;
    action.result_type = "string";
    if (action.item == "json") {
        const std::optional<std::string> type = lower_written_type(*body_read.type_args[0]);
        if (!type) {
            fail_hook(
                state, "TESSERA_IR_UNSUPPORTED",
                "this `json<T>()` type has no form in the app: use scalars, declared records, "
                "lists and `T | null`",
                body_read.span, "declare the shape as a `type` and name it");
            return std::nullopt;
        }
        action.result_type = *type;
    }
    if (!lower_url(state, *call.operands[1], names, action.args)) {
        return std::nullopt;
    }
    if (call.operands.size() == 3) {
        for (const jsx::ObjectProperty& property : call.operands[2]->properties) {
            if (property.key == "method") {
                action.callee = property.value->text;
            } else if (property.key == "headers") {
                for (const jsx::ObjectProperty& header : property.value->properties) {
                    action.headers.push_back(header.key);
                    if (!append(state, *header.value, names, action.args)) {
                        return std::nullopt;
                    }
                }
            } else {
                action.value = lower_component_expression(state, *property.value, names);
                if (!action.value) {
                    return std::nullopt;
                }
            }
        }
    }
    action.idempotent = action.callee == "GET" || action.callee == "HEAD";
    return action;
}

} // namespace tessera::compiler::lowering::internal
