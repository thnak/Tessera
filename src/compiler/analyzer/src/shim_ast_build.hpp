// SPDX-License-Identifier: MIT

// Small AST constructors shared by the shim rewrites that synthesise expressions
// (shim_location.cpp, shim_routes.cpp). The spans are the span of the construct being replaced, so
// a diagnostic on a synthesised node still points at the author's source.
#pragma once

#include "tessera/compiler/jsx/module_ast.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {

[[nodiscard]] inline ExprPtr make_identifier(std::string name, const Span& span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::Identifier;
    expr->span = span;
    expr->text = std::move(name);
    return expr;
}

[[nodiscard]] inline ExprPtr make_call(std::string callee, const Span& span) {
    auto call = std::make_unique<Expr>();
    call->kind = ExprKind::Call;
    call->span = span;
    call->height = 3;
    call->operands.push_back(make_identifier(std::move(callee), span));
    return call;
}

[[nodiscard]] inline ExprPtr make_member(ExprPtr object, std::string name, const Span& span) {
    auto member = std::make_unique<Expr>();
    member->kind = ExprKind::Member;
    member->span = span;
    member->height = object->height + 1;
    member->text = std::move(name);
    member->operands.push_back(std::move(object));
    return member;
}

[[nodiscard]] inline ExprPtr make_string(std::string value, const Span& span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::String;
    expr->span = span;
    expr->text = std::move(value);
    return expr;
}

[[nodiscard]] inline ExprPtr make_operator(ExprKind kind, std::string op,
                                           std::vector<ExprPtr> operands, const Span& span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = kind;
    expr->span = span;
    expr->text = std::move(op);
    for (const ExprPtr& operand : operands) {
        expr->height = std::max(expr->height, operand->height + 1);
    }
    expr->operands = std::move(operands);
    return expr;
}

[[nodiscard]] inline Statement make_const(std::string name, ExprPtr init, const Span& span) {
    Statement statement;
    statement.kind = StatementKind::Const;
    statement.span = span;
    statement.names.push_back(std::move(name));
    statement.init = std::move(init);
    return statement;
}

[[nodiscard]] inline ExprPtr make_boolean(bool value, const Span& span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::Boolean;
    expr->span = span;
    expr->boolean = value;
    return expr;
}

// `<service>.<method>(args...)`
[[nodiscard]] inline ExprPtr make_method_call(const std::string& service, std::string method,
                                              std::vector<ExprPtr> args, const Span& span) {
    auto call = make_call(std::string(), span);
    call->operands[0] = make_member(make_identifier(service, span), std::move(method), span);
    for (ExprPtr& arg : args) {
        call->height = std::max(call->height, arg->height + 1);
        call->operands.push_back(std::move(arg));
    }
    return call;
}

// `() => { <statements> }`
[[nodiscard]] inline ExprPtr make_block_arrow(std::vector<ExprPtr> statements, const Span& span) {
    auto arrow = std::make_unique<Expr>();
    arrow->kind = ExprKind::Arrow;
    arrow->span = span;
    arrow->arrow_block_body = true;
    arrow->height = 2;
    for (ExprPtr& statement : statements) {
        arrow->height = std::max(arrow->height, statement->height + 1);
        arrow->operands.push_back(std::move(statement));
    }
    return arrow;
}

[[nodiscard]] inline ExprPtr make_return(ExprPtr value, const Span& span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::Return;
    expr->span = span;
    expr->height = value->height + 1;
    expr->operands.push_back(std::move(value));
    return expr;
}

// `useEffect(<body>, [deps...]);` as a statement; `cleanup` (may be null) is returned from it.
[[nodiscard]] inline Statement make_effect(ExprPtr body_call, ExprPtr cleanup_call,
                                           const std::vector<std::string>& deps, const Span& span) {
    std::vector<ExprPtr> body;
    body.push_back(std::move(body_call));
    if (cleanup_call) {
        std::vector<ExprPtr> cleanup;
        cleanup.push_back(std::move(cleanup_call));
        body.push_back(make_return(make_block_arrow(std::move(cleanup), span), span));
    }
    auto call = make_call("useEffect", span);
    call->operands.push_back(make_block_arrow(std::move(body), span));
    auto list = std::make_unique<Expr>();
    list->kind = ExprKind::Array;
    list->span = span;
    list->height = 2;
    for (const std::string& dep : deps) {
        list->operands.push_back(make_identifier(dep, span));
    }
    call->operands.push_back(std::move(list));
    call->height = 7;
    Statement statement;
    statement.kind = StatementKind::Expression;
    statement.span = span;
    statement.init = std::move(call);
    return statement;
}

// `const <name> = useService<RouterService>();`
[[nodiscard]] inline Statement make_router_service_binding(std::string name, const Span& span) {
    auto service = make_call("useService", span);
    auto type = std::make_unique<TypeNode>();
    type->kind = TypeKind::Name;
    type->span = span;
    type->text = "RouterService";
    service->type_args.push_back(std::move(type));
    return make_const(std::move(name), std::move(service), span);
}

// `const <name> = useObservable(<service>.<member>);`
[[nodiscard]] inline Statement make_observable_read(std::string name, const std::string& service,
                                                    std::string member, const Span& span) {
    auto observe = make_call("useObservable", span);
    observe->operands.push_back(
        make_member(make_identifier(service, span), std::move(member), span));
    return make_const(std::move(name), std::move(observe), span);
}

// `const <name> = useObservable(<service>.<member>("<key>"));`, a keyed observable (issue #1118).
[[nodiscard]] inline Statement make_keyed_observable_read(std::string name,
                                                          const std::string& service,
                                                          std::string member, std::string key,
                                                          const Span& span) {
    auto observe = make_call("useObservable", span);
    auto read = make_call(std::string(), span);
    read->operands[0] = make_member(make_identifier(service, span), std::move(member), span);
    read->operands.push_back(make_string(std::move(key), span));
    observe->operands.push_back(std::move(read));
    return make_const(std::move(name), std::move(observe), span);
}

} // namespace tessera::compiler::jsx::shim
