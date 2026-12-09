// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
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
constexpr std::string_view kParamsBinding = "tesseraRouterParams";
constexpr std::string_view kMembers[] = {"pathname", "search", "hash"};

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
            reads.push_back(make_observable_read(binding.local, std::string(kBinding), binding.key,
                                                 binding.span));
        }
    }
    item.body = std::move(kept);
    if (reads.empty()) {
        return;
    }
    reads.insert(reads.begin(), make_router_service_binding(std::string(kBinding), first_span));
    item.body.insert(item.body.begin(), std::make_move_iterator(reads.begin()),
                     std::make_move_iterator(reads.end()));
}

// `useParams<"id" | "slug">()` or `useParams<{ id: string }>()`: the type names the params the
// route declares (all strings, as in react-router), and every destructured name has to be one.
bool params_type_ok(const TypeNode& type, const Statement& statement, DiagnosticSink& sink) {
    std::vector<std::string> declared;
    bool ok = true;
    const auto collect = [&](const TypeNode& literal) {
        if (literal.kind == TypeKind::StringLiteral) {
            declared.push_back(literal.text);
        } else {
            ok = false;
        }
    };
    if (type.kind == TypeKind::Object) {
        for (const TypeMember& member : type.members) {
            if (member.type && member.type->kind == TypeKind::Name &&
                member.type->text == "string") {
                declared.push_back(member.name);
            } else {
                ok = false;
            }
        }
    } else if (type.kind == TypeKind::Union) {
        for (const TypePtr& child : type.children) {
            if (child) {
                collect(*child);
            }
        }
    } else {
        collect(type);
    }
    if (!ok) {
        sink.error(kForm, "the type argument of `useParams` names string params", statement.span,
                   "write useParams<\"id\">() or useParams<{ id: string }>(); a route param is a "
                   "string, convert it where it is used");
        return false;
    }
    for (const PatternBinding& binding : statement.object_pattern) {
        if (std::ranges::find(declared, binding.key) == declared.end()) {
            sink.error(kForm, "the param `" + binding.key + "` is not in the type argument",
                       binding.span, "add it to the type of `useParams`");
            return false;
        }
    }
    return true;
}

// `const { id } = useParams();`: one keyed read of the router's `param` observable per name.
void rewrite_params_component(ModuleItem& item, DiagnosticSink& sink, const std::string& local) {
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
                           call.type_args.size() <= 1;
        if (plain && !call.type_args.empty() &&
            !params_type_ok(*call.type_args[0], statement, sink)) {
            continue;
        }
        if (!plain) {
            sink.error(kForm, "`useParams` is not written in its accepted form", statement.span,
                       "write `const { id } = useParams();`; the params object itself has no "
                       "form, destructure the names the route declares");
            continue;
        }
        if (first_span.length == 0) {
            first_span = statement.span;
        }
        for (const PatternBinding& binding : statement.object_pattern) {
            reads.push_back(make_keyed_observable_read(binding.local, std::string(kParamsBinding),
                                                       "param", binding.key, binding.span));
        }
    }
    item.body = std::move(kept);
    if (reads.empty()) {
        return;
    }
    reads.insert(reads.begin(),
                 make_router_service_binding(std::string(kParamsBinding), first_span));
    item.body.insert(item.body.begin(), std::make_move_iterator(reads.begin()),
                     std::make_move_iterator(reads.end()));
}

} // namespace

void rewrite_params(Module& module, DiagnosticSink& sink, const std::string& local) {
    if (local.empty()) {
        return;
    }
    for (ModuleItem& item : module.items) {
        if (item.kind == ItemKind::Component) {
            rewrite_params_component(item, sink, local);
        } else if (item.kind == ItemKind::Hook) {
            for (const Statement& statement : item.body) {
                if (statement.init && is_location_call(*statement.init, local)) {
                    sink.error(kForm, "`useParams` is not accepted inside a custom hook",
                               statement.span,
                               "call `useParams` in the component and pass the value to the hook");
                }
            }
        }
    }
}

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
