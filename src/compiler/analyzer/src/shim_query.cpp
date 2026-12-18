// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
#include "shim_query.hpp"
#include "shim_walk.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";
constexpr std::string_view kUnsupported = "TESSERA_SHIM_UNSUPPORTED";
constexpr std::string_view kShape = "write `const q = useQuery({ queryKey: [\"items\", tenant, "
                                    "id], queryFn: () => api.load(id) });`";

bool is_query_call(const Statement& statement) {
    const Expr* call = statement.init.get();
    return call != nullptr && call->kind == ExprKind::Call && !call->operands.empty() &&
           call->operands[0] && call->operands[0]->kind == ExprKind::Identifier &&
           call->operands[0]->text == "useQuery";
}

// A key part is read every frame, so it is a pure value: no call, function or JSX.
bool is_pure(const Expr& expr) {
    switch (expr.kind) {
    case ExprKind::Call:
    case ExprKind::Arrow:
    case ExprKind::Jsx:
    case ExprKind::Block:
    case ExprKind::If:
    case ExprKind::Switch:
    case ExprKind::Try:
    case ExprKind::AsyncFunction:
        return false;
    default:
        break;
    }
    return std::ranges::all_of(expr.operands,
                               [](const ExprPtr& operand) { return operand && is_pure(*operand); });
}

ObjectProperty* find_property(Expr& object, std::string_view key) {
    for (ObjectProperty& property : object.properties) {
        if (property.key == key) {
            return &property;
        }
    }
    return nullptr;
}

// The rewrite of one statement; false (after reporting) leaves it as written.
bool expand(Statement& statement, DiagnosticSink& sink) {
    Expr& call = *statement.init;
    const bool plain = statement.kind == StatementKind::Const && !statement.array_pattern &&
                       statement.object_pattern.empty() && statement.names.size() == 1 &&
                       call.operands.size() == 2 && call.operands[1] &&
                       call.operands[1]->kind == ExprKind::Object &&
                       call.operands[1]->spread_base == nullptr;
    if (!plain) {
        sink.error(kForm, "`useQuery` is not written in its accepted form", statement.span,
                   std::string(kShape));
        return false;
    }
    Expr& options = *call.operands[1];
    for (const ObjectProperty& property : options.properties) {
        if (property.key != "queryKey" && property.key != "queryFn") {
            sink.error(kUnsupported,
                       "`" + property.key +
                           "` is not an option of `useQuery` yet: V1 reads a typed service "
                           "method with `queryKey` and `queryFn` (query-v1.md section 5)",
                       property.key_span, "use `useResource` for `suspend`, or a native binding");
            return false;
        }
    }
    ObjectProperty* key = find_property(options, "queryKey");
    ObjectProperty* fn = find_property(options, "queryFn");
    if (key == nullptr || fn == nullptr || !key->value || !fn->value) {
        sink.error(kForm, "`useQuery` needs `queryKey` and `queryFn`", statement.span,
                   std::string(kShape));
        return false;
    }
    // ADR-075 section 3: the key is a tuple of typed values and the user or tenant scope is
    // mandatory, so a key is a type name followed by at least one scope part, never a bare name.
    const Expr& tuple = *key->value;
    const bool key_ok = tuple.kind == ExprKind::Array && tuple.operands.size() >= 2 &&
                        tuple.operands[0] && tuple.operands[0]->kind == ExprKind::String &&
                        !tuple.operands[0]->text.empty() &&
                        std::ranges::all_of(tuple.operands, [](const ExprPtr& part) {
                            return part && is_pure(*part) && part->kind != ExprKind::Null;
                        });
    if (!key_ok) {
        sink.error(
            kForm,
            "a `queryKey` is `[\"type\", scope, ...params]`: a literal type name and a scope "
            "(the user or tenant), as pure values",
            key->value->span, "write `queryKey: [\"items\", tenantId, id]`");
        return false;
    }
    // `queryFn: () => service.method(arg)`: one call of a service method, at most one argument (the
    // resource key is that argument; several need the method's parameter names, so use
    // useResource).
    Expr& arrow = *fn->value;
    Expr* body = arrow.kind == ExprKind::Arrow && arrow.params.empty() && !arrow.arrow_block_body &&
                         arrow.operands.size() == 1
                     ? arrow.operands[0].get()
                     : nullptr;
    const bool fn_ok = body != nullptr && body->kind == ExprKind::Call && !body->operands.empty() &&
                       body->operands[0] && body->operands[0]->kind == ExprKind::Member &&
                       body->operands[0]->operands.size() == 1 && body->operands[0]->operands[0] &&
                       body->operands[0]->operands[0]->kind == ExprKind::Identifier &&
                       body->operands[0]->text != "[]";
    if (!fn_ok) {
        sink.error(
            kForm,
            "`queryFn` is `() => service.method(arg)`: a typed service method, never a URL or "
            "a `fetch` chain",
            fn->value->span, "declare the call as a method of a `useService` interface");
        return false;
    }
    if (body->operands.size() > 2 || (body->operands.size() == 2 && !is_pure(*body->operands[1]))) {
        sink.error(kUnsupported,
                   "`queryFn` passes at most one pure argument to the method; use `useResource` "
                   "with a key record for more",
                   body->span, "write `() => api.load(id)`");
        return false;
    }
    const Span span = statement.span;
    auto resource = make_call("useResource", span);
    resource->operands.push_back(std::move(body->operands[0]));
    if (body->operands.size() == 2) {
        resource->operands.push_back(std::move(body->operands[1]));
    } else {
        auto empty = std::make_unique<Expr>();
        empty->kind = ExprKind::Object;
        empty->span = span;
        resource->operands.push_back(std::move(empty));
    }
    for (const ExprPtr& operand : resource->operands) {
        resource->height = std::max(resource->height, operand->height + 1);
    }
    statement.init = std::move(resource);
    return true;
}

// `q.isPending` and its siblings as comparisons over the resource's own members.
ExprPtr status_is(const std::string& name, std::string_view status, const Span& span) {
    std::vector<ExprPtr> operands;
    operands.push_back(make_member(make_identifier(name, span), "status", span));
    operands.push_back(make_string(std::string(status), span));
    return make_operator(ExprKind::Binary, "===", std::move(operands), span);
}

struct MemberRewriter {
    const std::vector<std::string>* names;
    DiagnosticSink* sink;

    bool operator()(JsxNode&) const {
        return true;
    }
    bool operator()(Expr& expr) const {
        if (expr.kind != ExprKind::Member || expr.operands.size() != 1 || !expr.operands[0] ||
            expr.operands[0]->kind != ExprKind::Identifier ||
            std::ranges::find(*names, expr.operands[0]->text) == names->end()) {
            return true;
        }
        const std::string name = expr.operands[0]->text;
        const std::string member = expr.text;
        const Span span = expr.span;
        ExprPtr replacement;
        if (member == "isPending") {
            replacement = status_is(name, "loading", span);
        } else if (member == "isFetching") {
            std::vector<ExprPtr> parts;
            parts.push_back(status_is(name, "loading", span));
            parts.push_back(status_is(name, "refreshing", span));
            replacement = make_operator(ExprKind::Binary, "||", std::move(parts), span);
        } else if (member == "isError") {
            std::vector<ExprPtr> parts;
            parts.push_back(make_member(make_identifier(name, span), "error", span));
            parts.push_back(make_string("", span));
            replacement = make_operator(ExprKind::Binary, "!==", std::move(parts), span);
        } else if (member != "data" && member != "error" && member != "status") {
            sink->error(kUnsupported,
                        "`" + name + "." + member +
                            "` is not available on a query result yet: `data`, `error`, `status`, "
                            "`isPending`, `isFetching` and `isError` are",
                        span, "see the coverage table of query-v1.md section 5");
            return false;
        }
        if (replacement) {
            // Rewritten in place: the node keeps its identity and span in the parent.
            expr.kind = replacement->kind;
            expr.text = std::move(replacement->text);
            expr.height = replacement->height;
            expr.operands = std::move(replacement->operands);
            return false;
        }
        return true;
    }
};

void rewrite_component(ModuleItem& item, DiagnosticSink& sink) {
    std::vector<std::string> names;
    for (Statement& statement : item.body) {
        if (is_query_call(statement) && expand(statement, sink)) {
            names.push_back(statement.names.front());
        }
    }
    if (names.empty()) {
        return;
    }
    MemberRewriter rewriter{&names, &sink};
    walk_item(item, rewriter);
}

} // namespace

void rewrite_query_hooks(Module& module, DiagnosticSink& sink) {
    // A developer-owned hook of the same name keeps its meaning (custom-hooks-v1.md).
    const bool shadowed = std::ranges::any_of(module.items, [](const ModuleItem& item) {
        return item.kind == ItemKind::Hook && item.name == "useQuery";
    });
    if (shadowed) {
        return;
    }
    for (ModuleItem& item : module.items) {
        if (item.kind == ItemKind::Component) {
            rewrite_component(item, sink);
        }
    }
}

} // namespace tessera::compiler::jsx::shim
