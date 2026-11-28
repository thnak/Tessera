// SPDX-License-Identifier: MIT

#include "shim_location.hpp"

#include <algorithm>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";
constexpr std::string_view kBinding = "tesseraRouterLocation";
constexpr std::string_view kMembers[] = {"pathname", "search", "hash"};

ExprPtr identifier(std::string name, const Span& span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::Identifier;
    expr->span = span;
    expr->text = std::move(name);
    return expr;
}

ExprPtr call_of(std::string callee, const Span& span) {
    auto call = std::make_unique<Expr>();
    call->kind = ExprKind::Call;
    call->span = span;
    call->height = 3;
    call->operands.push_back(identifier(std::move(callee), span));
    return call;
}

Statement const_statement(std::string name, ExprPtr init, const Span& span) {
    Statement statement;
    statement.kind = StatementKind::Const;
    statement.span = span;
    statement.names.push_back(std::move(name));
    statement.init = std::move(init);
    return statement;
}

bool is_location_call(const Expr& expr, const std::string& local) {
    return expr.kind == ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
           expr.operands[0]->kind == ExprKind::Identifier && expr.operands[0]->text == local;
}

bool is_member(std::string_view key) {
    return std::ranges::find(kMembers, key) != std::end(kMembers);
}

void rewrite_component(ModuleItem& item, DiagnosticSink& sink, const std::string& local) {
    std::vector<Statement> kept;
    std::vector<Statement> reads;
    Span first_span;
    kept.reserve(item.body.size());
    for (Statement& statement : item.body) {
        if (!statement.init || !is_location_call(*statement.init, local)) {
            kept.push_back(std::move(statement));
            continue;
        }
        const Expr& call = *statement.init;
        const bool plain = statement.kind == StatementKind::Const && !statement.array_pattern &&
                           !statement.object_pattern.empty() && call.operands.size() == 1 &&
                           call.type_args.empty();
        if (!plain) {
            sink.error(kForm, "`useLocation` is not written in its accepted form", statement.span,
                       "write `const { pathname, search, hash } = useLocation();`; the "
                       "location object itself has no form");
            continue;
        }
        bool ok = true;
        for (const PatternBinding& binding : statement.object_pattern) {
            if (!is_member(binding.key)) {
                sink.error(kForm, "`" + binding.key + "` of `useLocation` has no equivalent",
                           binding.span,
                           "only pathname, search and hash are read from the route; keep state "
                           "in a typed route param or useState");
                ok = false;
            }
        }
        if (!ok) {
            continue;
        }
        if (first_span.length == 0) {
            first_span = statement.span;
        }
        for (const PatternBinding& binding : statement.object_pattern) {
            auto member = std::make_unique<Expr>();
            member->kind = ExprKind::Member;
            member->span = binding.span;
            member->height = 2;
            member->text = binding.key;
            member->operands.push_back(identifier(std::string(kBinding), binding.span));
            auto observe = call_of("useObservable", binding.span);
            observe->operands.push_back(std::move(member));
            reads.push_back(const_statement(binding.local, std::move(observe), binding.span));
        }
    }
    item.body = std::move(kept);
    if (reads.empty()) {
        return;
    }
    auto service = call_of("useService", first_span);
    auto type = std::make_unique<TypeNode>();
    type->kind = TypeKind::Name;
    type->span = first_span;
    type->text = "RouterService";
    service->type_args.push_back(std::move(type));
    reads.insert(reads.begin(),
                 const_statement(std::string(kBinding), std::move(service), first_span));
    item.body.insert(item.body.begin(), std::make_move_iterator(reads.begin()),
                     std::make_move_iterator(reads.end()));
}

} // namespace

void rewrite_location(Module& module, DiagnosticSink& sink, const std::string& local) {
    if (local.empty()) {
        return;
    }
    for (ModuleItem& item : module.items) {
        if (item.kind == ItemKind::Component) {
            rewrite_component(item, sink, local);
        } else if (item.kind == ItemKind::Hook) {
            for (const Statement& statement : item.body) {
                if (statement.init && is_location_call(*statement.init, local)) {
                    sink.error(kForm, "`useLocation` is not accepted inside a custom hook",
                               statement.span,
                               "call `useLocation` in the component and pass the path to the hook");
                }
            }
        }
    }
}

} // namespace tessera::compiler::jsx::shim
