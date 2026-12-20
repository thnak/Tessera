// SPDX-License-Identifier: MIT

// `useMutation(service.method, { onSuccess, onError, invalidates })` and the calls on its binding
// (ADR-115, issue #1525, docs/specs/query-v1.md section 3):
//
//   const save = useMutation(api.saveItem, { onSuccess: () => setOpen(false), invalidates: [items]
//   }); <Button onClick={() => save.mutate(id, name)} disabled={save.isPending} />
//   <Text>{save.error}</Text>
//
// The form is checked when the hook pass meets the statement, so the symbol exists for the order
// checks; the service, the method, the callbacks and the invalidated resources are resolved after
// `check_services`, which declares the `useService` bindings the call names.

#include "expr_walk.hpp"
#include "reporter.hpp"

#include <string>

namespace tessera::compiler::rules {
namespace {

using jsx::Expr;
using jsx::ExprKind;
using jsx::Statement;
using jsx::StatementKind;

constexpr std::string_view kHookArg = "TESSERA_REACT_HOOK_ARG";
constexpr std::string_view kHookForm = "TESSERA_REACT_HOOK_FORM";
constexpr std::string_view kMethod = "TESSERA_REACT_SERVICE_METHOD";

constexpr std::string_view kMutationShape =
    "write `const save = useMutation(api.saveItem, { onSuccess: () => setOpen(false), invalidates: "
    "[items] });`";

const MutationInfo* find_mutation(const ComponentAnalysis& analysis, std::string_view name) {
    for (const MutationInfo& info : analysis.mutations) {
        if (info.name == name) {
            return &info;
        }
    }
    return nullptr;
}

} // namespace

bool is_mutation_call(const Expr& call) {
    return callee_name(call) == "useMutation";
}

// `save.mutate(...)` on a recorded mutation binding.
const MutationInfo* mutate_receiver(const ComponentAnalysis& analysis, const Expr& call) {
    if (call.kind != ExprKind::Call || call.operands.empty() || !call.operands[0]) {
        return nullptr;
    }
    const Expr& callee = *call.operands[0];
    if (callee.kind != ExprKind::Member || callee.text != "mutate" || callee.operands.empty() ||
        !callee.operands[0] || callee.operands[0]->kind != ExprKind::Identifier) {
        return nullptr;
    }
    const Symbol* symbol = analysis.find(callee.operands[0]->text);
    if (symbol == nullptr || symbol->kind != SymbolKind::Mutation) {
        return nullptr;
    }
    return find_mutation(analysis, symbol->name);
}

void check_mutation(Context& ctx, std::size_t index, const Statement& statement, const Expr& call) {
    MutationInfo info;
    info.statement = index;
    info.span = statement.span;
    if (statement.kind != StatementKind::Const || statement.array_pattern ||
        statement.names.size() != 1) {
        ctx.error(kHookForm, "`useMutation` is not written in its accepted form", statement.span,
                  std::string(kMutationShape));
        return;
    }
    info.name = statement.names.front();
    add_symbol(ctx, info.name, SymbolKind::Mutation, statement.span, index);
    // operand 0 is the callee: the service method and an optional options object follow.
    if (call.operands.size() < 2 || call.operands.size() > 3) {
        ctx.error(kHookArg, "`useMutation` takes a service method and optional options", call.span,
                  std::string(kMutationShape));
        return;
    }
    const Expr& method = *call.operands[1];
    if (method.kind != ExprKind::Member || method.operands.size() != 1 || !method.operands[0] ||
        method.operands[0]->kind != ExprKind::Identifier || method.text == "[]") {
        ctx.error(kHookArg,
                  "the first argument of `useMutation` is a method of a `useService` binding, not "
                  "a URL, a `mutationFn` or a function",
                  method.span, std::string(kMutationShape));
        return;
    }
    info.service_binding = method.operands[0]->text;
    info.method = method.text;
    if (call.operands.size() == 3) {
        const Expr& options = *call.operands[2];
        if (options.kind != ExprKind::Object || options.spread_base != nullptr) {
            ctx.error(kHookArg, "the options of `useMutation` are one object literal", options.span,
                      "write `{ onSuccess: () => ..., invalidates: [items] }`");
            return;
        }
        for (const jsx::ObjectProperty& property : options.properties) {
            const Expr* value = property.value.get();
            if (property.key == "onSuccess" || property.key == "onError") {
                if (value == nullptr || value->kind != ExprKind::Arrow || !value->params.empty()) {
                    ctx.error(kHookArg,
                              "`" + property.key +
                                  "` is an arrow without parameters made of setter and service "
                                  "calls",
                              value != nullptr ? value->span : property.key_span,
                              "write `" + property.key + ": () => setOpen(false)`");
                    return;
                }
                (property.key == "onSuccess" ? info.on_success : info.on_error) = value;
            } else if (property.key == "invalidates") {
                if (value == nullptr || value->kind != ExprKind::Array) {
                    ctx.error(kHookArg,
                              "`invalidates` is an array of the `useResource` bindings the "
                              "mutation makes stale",
                              value != nullptr ? value->span : property.key_span,
                              "write `invalidates: [items]`");
                    return;
                }
                for (const jsx::ExprPtr& element : value->operands) {
                    if (!element || element->kind != ExprKind::Identifier) {
                        ctx.error(kHookArg, "each `invalidates` entry is a `useResource` binding",
                                  element ? element->span : value->span,
                                  "name the resource, for example `invalidates: [items]`");
                        return;
                    }
                    info.invalidates.push_back(element->text);
                }
            } else {
                ctx.error(kHookArg,
                          "`" + property.key +
                              "` is not an option of `useMutation`; V1 has `onSuccess`, "
                              "`onError` and `invalidates` (optimistic updates, retry and "
                              "`mutationFn` are not in V1)",
                          property.key_span, std::string(kMutationShape));
                return;
            }
        }
    }
    ctx.out.mutations.push_back(std::move(info));
}

void check_mutation_services(Context& ctx) {
    auto& mutations = ctx.out.mutations;
    for (std::size_t at = 0; at < mutations.size();) {
        MutationInfo& info = mutations[at];
        const Symbol* binding = ctx.out.find(info.service_binding);
        const ServiceUseInfo* use = nullptr;
        if (binding != nullptr && binding->kind == SymbolKind::Service) {
            for (const ServiceUseInfo& candidate : ctx.out.service_uses) {
                if (candidate.name == binding->name) {
                    use = &candidate;
                    break;
                }
            }
        }
        if (use == nullptr || use->decl == nullptr) {
            ctx.error(kHookArg,
                      "`" + info.service_binding +
                          "` is not a `useService` binding; `useMutation` calls a service method",
                      info.span, "declare `const api = useService<Api>();` above it");
            mutations.erase(mutations.begin() + static_cast<std::ptrdiff_t>(at));
            continue;
        }
        if (use->statement >= info.statement) {
            ctx.error("TESSERA_REACT_HOOK_ORDER",
                      "`" + info.service_binding + "` is used before the hook that declares it",
                      info.span, "move the `useService` above this statement");
            mutations.erase(mutations.begin() + static_cast<std::ptrdiff_t>(at));
            continue;
        }
        const services::ManifestMethod* method = use->decl->find_method(info.method);
        if (method == nullptr) {
            // Issue #1559 step 3: the provider of `useMutation` is the service method, so a method
            // the app manifest does not list is a compile error naming the hook, the provider and
            // the entry to add, not a mutation that silently does nothing.
            ctx.error(kMethod,
                      "`useMutation` provider `" + use->service + "." + info.method +
                          "` is missing from `ui/services.json`",
                      info.span,
                      "add `{ \"name\": \"" + info.method +
                          "\", \"params\": [ ... ], \"returns\": \"void\" }` to `methods` of `" +
                          use->service + "` in `ui/services.json`");
            mutations.erase(mutations.begin() + static_cast<std::ptrdiff_t>(at));
            continue;
        }
        for (const services::ManifestParam& param : method->params) {
            info.params.emplace_back(param.name, param.type);
        }
        bool ok = true;
        for (const Expr* callback : {info.on_success, info.on_error}) {
            if (callback != nullptr && !is_inline_handler_arrow(ctx, *callback)) {
                ctx.error(kHookArg,
                          "a `useMutation` callback is made of setter, dispatch and service calls "
                          "only",
                          callback->span,
                          "move other work into a `useEffect` that reads the mutation state");
                ok = false;
            }
        }
        for (const std::string& name : info.invalidates) {
            const Symbol* resource = ctx.out.find(name);
            if (resource == nullptr || resource->kind != SymbolKind::Resource ||
                resource->statement >= info.statement) {
                ctx.error(kHookArg,
                          "`" + name +
                              "` is not a `useResource` binding declared above this mutation",
                          info.span, "list the resource bindings the write makes stale");
                ok = false;
            }
        }
        if (!ok) {
            mutations.erase(mutations.begin() + static_cast<std::ptrdiff_t>(at));
            continue;
        }
        ++at;
    }
}

} // namespace tessera::compiler::rules
