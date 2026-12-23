// SPDX-License-Identifier: MIT

// `useService<T>()` and the calls on its binding (ADR-050 section 3.1,
// docs/specs/services-manifest- v1.md section 3, issue #177):
//
//   const nav = useService<Navigator>();                 // top level of the component body
//   <Button onClick={() => nav.push("/compose")} />      // a call in a handler or an effect
//
// `check_services` resolves `T` against the project's services manifest and records the use;
// `check_service_calls` then checks every mention of the binding: only calls of a manifest method
// with the declared number of arguments, only inside a function (a plain method result is not
// reactive, so a call while rendering is rejected), and never the service as a value. Lowering
// reads what was recorded, so it needs no manifest of its own.

#include "async_join.hpp"
#include "async_task.hpp"
#include "expr_walk.hpp"
#include "reporter.hpp"
#include "tessera/compiler/services/builtin_services.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace tessera::compiler::rules {

using jsx::Expr;
using jsx::ExprKind;

namespace {

constexpr std::string_view kForm = "TESSERA_REACT_HOOK_FORM";
constexpr std::string_view kUnknown = "TESSERA_REACT_SERVICE_UNKNOWN";
constexpr std::string_view kMethod = "TESSERA_REACT_SERVICE_METHOD";
constexpr std::string_view kRender = "TESSERA_REACT_SERVICE_CALL_IN_RENDER";
constexpr std::string_view kValue = "TESSERA_REACT_SERVICE_VALUE";
constexpr std::string_view kAsync = "TESSERA_REACT_SERVICE_ASYNC";

// The `ui/services.json` entry a `useService<T>()` author adds (issue #1559 step 3): the
// diagnostic names the hook, the provider and the exact entry, so a missing provider is fixed at
// the compiler like TESSERA_BEHAVIOR_TARGET_UNUSED, not discovered as a run-time no-op.
std::string service_entry(const std::string& name) {
    return "\"name\": \"" + name + "\", \"cpp\": { ... }, \"methods\": [ ... ]";
}

std::string method_names(const services::ManifestService& service) {
    std::string names;
    for (const services::ManifestMethod& method : service.methods) {
        names += (names.empty() ? "" : ", ") + method.name;
    }
    return names.empty() ? "none" : names;
}

// The `ServiceUseInfo` of a binding, or null when `name` is not a service binding.
const ServiceUseInfo* find_use(const ComponentAnalysis& analysis, std::string_view name) {
    for (const ServiceUseInfo& use : analysis.service_uses) {
        if (use.name == name) {
            return &use;
        }
    }
    return nullptr;
}

// The receiver of a `svc.method(...)` call when it is a service binding, else null.
const ServiceUseInfo* service_receiver(const ComponentAnalysis& analysis, const Expr& call) {
    if (call.kind != ExprKind::Call || call.operands.empty() || !call.operands[0]) {
        return nullptr;
    }
    const Expr& callee = *call.operands[0];
    if (callee.kind != ExprKind::Member || callee.operands.empty() || !callee.operands[0] ||
        callee.operands[0]->kind != ExprKind::Identifier) {
        return nullptr;
    }
    const Symbol* symbol = analysis.find(callee.operands[0]->text);
    if (symbol == nullptr || symbol->kind != SymbolKind::Service) {
        return nullptr;
    }
    return find_use(analysis, symbol->name);
}

// A literal argument whose kind cannot be the manifest's parameter type. Anything that is not a
// plain literal (a prop, a state value, an event field) is checked later, where its type is known.
bool literal_mismatch(const Expr& argument, std::string_view type) {
    switch (argument.kind) {
    case ExprKind::String:
    case ExprKind::Template:
        return type != "string";
    case ExprKind::Boolean:
        return type != "bool" && type != "boolean";
    case ExprKind::Number: {
        const bool integral = argument.text.find_first_of(".eE") == std::string::npos;
        return !(type == "float" || type == "double" || (type == "int" && integral));
    }
    default:
        return false;
    }
}

class CallScanner {
public:
    explicit CallScanner(Context& ctx)
        : ctx_(ctx) {}

    void scan(const Expr& expr, bool in_function) {
        if (expr.kind == ExprKind::Arrow) {
            const bool outer_async = async_arrow_;
            async_arrow_ = expr.is_async;
            scan_children(expr, true);
            async_arrow_ = outer_async;
            return;
        }
        // Issue #1524: `const task = api.load(id)` binds a `Task<T>` local in an async body.
        // `async_task.cpp` checks that the local is awaited once and nowhere read as a value.
        if (expr.kind == ExprKind::Const && async_arrow_ && expr.array_pattern.empty() &&
            expr.operands.size() == 1 && expr.operands[0] &&
            expr.operands[0]->kind == ExprKind::Call &&
            service_receiver(ctx_.out, *expr.operands[0]) != nullptr) {
            task_calls_.push_back(expr.operands[0].get());
        }
        if (is_mutation_call(expr)) {
            // The first argument names a service method as a value (`useMutation(api.save, ...)`);
            // mutation.cpp checks it. Only the callbacks are scanned here, inside a function.
            if (expr.operands.size() == 3 && expr.operands[2]) {
                for (const jsx::ObjectProperty& property : expr.operands[2]->properties) {
                    if (property.value && property.value->kind == ExprKind::Arrow) {
                        scan(*property.value, false);
                    }
                }
            }
            return;
        }
        if (const MutationInfo* mutation = mutate_receiver(ctx_.out, expr)) {
            check_mutate(expr, *mutation, in_function);
            for (std::size_t i = 1; i < expr.operands.size(); ++i) {
                scan(*expr.operands[i], in_function);
            }
            return;
        }
        if (is_resource_call(expr)) {
            // The first argument names a service method as a value (`useResource(api.load, ...)`);
            // resource.cpp checks it. Only the key and the options are scanned here.
            for (std::size_t i = 2; i < expr.operands.size(); ++i) {
                scan(*expr.operands[i], in_function);
            }
            return;
        }
        if (expr.kind == ExprKind::Unary && expr.text == "await" && expr.operands.size() == 1 &&
            expr.operands[0]) {
            // Issue #1524: the call under an `await` is the one place an async method is legal.
            awaited_.push_back(expr.operands[0].get());
        }
        mark_chain(expr);
        if (const ServiceUseInfo* use = service_receiver(ctx_.out, expr); use != nullptr) {
            check_call(expr, *use, in_function);
            // The receiver is not a value use; only the arguments are scanned further.
            for (std::size_t i = 1; i < expr.operands.size(); ++i) {
                scan(*expr.operands[i], in_function);
            }
            return;
        }
        if (expr.kind == ExprKind::Identifier) {
            const Symbol* symbol = ctx_.out.find(expr.text);
            if (symbol != nullptr && symbol->kind == SymbolKind::Service) {
                ctx_.error(kValue,
                           "service `" + expr.text + "` is only used by calling one of its methods",
                           expr.span, "write `" + expr.text + ".method(...)` in a handler");
            }
            return;
        }
        scan_children(expr, in_function);
    }

    void scan_jsx(const jsx::JsxNode& node) {
        auto visit = [this](const Expr& child) { scan(child, false); };
        for_each_jsx_expr(node, visit);
    }

private:
    void scan_children(const Expr& expr, bool in_function) {
        auto visit = [this, in_function](const Expr& child) { scan(child, in_function); };
        for_each_child(expr, visit);
    }

    void check_call(const Expr& call, const ServiceUseInfo& use, bool in_function) {
        const Expr& callee = *call.operands[0];
        const std::string text = use.name + "." + callee.text;
        if (!in_function) {
            ctx_.error(kRender,
                       "`" + text +
                           "(...)` is called while rendering; a service call is a side "
                           "effect and may only run in a handler or an effect",
                       call.span, "move the call into an event handler or `useEffect`");
            return;
        }
        const services::ManifestMethod* method = use.decl->find_method(callee.text);
        if (method == nullptr) {
            ctx_.error(kMethod,
                       "service `" + use.service + "` lists no method `" + callee.text + "`",
                       callee.span, "the manifest lists: " + method_names(*use.decl));
            return;
        }
        // A sync method is legal only when it is not awaited; an async one when awaited, chained
        // or bound to a task local.
        const bool awaited = std::ranges::find(awaited_, &call) != awaited_.end();
        const bool chained = std::ranges::find(chained_, &call) != chained_.end();
        const bool task = std::ranges::find(task_calls_, &call) != task_calls_.end();
        if (method->async ? !(awaited || chained || task) : awaited) {
            ctx_.error(
                kAsync,
                method->async
                    ? "`" + text +
                          "` is an async method: await it in an async handler or chain it with "
                          "`.then`/`.catch`"
                    : "`" + text +
                          "` is not declared `async` in the manifest, so it cannot be awaited",
                call.span,
                method->async ? "write `await " + text + "(...)` inside an async handler, or `" +
                                    text + "(...).then(...).catch(...)`"
                              : "remove the `await`, or mark the method `\"async\": true`");
            return;
        }
        const std::size_t given = call.operands.size() - 1;
        if (given != method->params.size()) {
            ctx_.error(kMethod,
                       "`" + text + "` takes " + std::to_string(method->params.size()) +
                           " argument(s), not " + std::to_string(given),
                       call.span,
                       "the manifest declares " + method->name + "(" + params_text(*method) + ")");
            return;
        }
        for (std::size_t i = 0; i < given; ++i) {
            const Expr& argument = *call.operands[i + 1];
            const services::ManifestParam& param = method->params[i];
            if (literal_mismatch(argument, param.type)) {
                ctx_.error(kMethod,
                           "argument " + std::to_string(i + 1) + " of `" + text + "` (`" +
                               param.name + "`) is declared `" + param.type +
                               "`, which this literal is not",
                           argument.span);
            }
        }
    }

    // ADR-124: the base call of a `.then`/`.catch`/`.finally` chain, and the async call a `.then`
    // arrow returns as its whole body, are consumed by the chain, which is the other place an async
    // method is legal.
    void mark_chain(const Expr& expr) {
        // ADR-124 slice 6: the calls in the literal array of a `Promise.*` are consumed by the
        // join.
        if (arrow_detail::is_join_call(expr) && expr.operands.size() == 2 && expr.operands[1] &&
            expr.operands[1]->kind == ExprKind::Array) {
            for (const jsx::ExprPtr& member : expr.operands[1]->operands) {
                if (member) {
                    chained_.push_back(member.get());
                }
            }
        }
        const Expr* current = &expr;
        while (current->kind == ExprKind::Call && !current->operands.empty() &&
               current->operands[0] && current->operands[0]->kind == ExprKind::Member &&
               (current->operands[0]->text == "then" || current->operands[0]->text == "catch" ||
                current->operands[0]->text == "finally") &&
               !current->operands[0]->operands.empty()) {
            if (current->operands.size() == 2 && current->operands[1] &&
                current->operands[1]->kind == ExprKind::Arrow &&
                !current->operands[1]->arrow_block_body &&
                current->operands[1]->operands.size() == 1) {
                chained_.push_back(current->operands[1]->operands[0].get());
            }
            current = current->operands[0]->operands[0].get();
        }
        if (current != &expr) {
            chained_.push_back(current);
        }
    }

    // `save.mutate(a, b)`: a side effect, so only in a function, with the method's arguments.
    void check_mutate(const Expr& call, const MutationInfo& mutation, bool in_function) {
        const std::string text = mutation.name + ".mutate";
        if (!in_function) {
            ctx_.error(kRender,
                       "`" + text +
                           "(...)` is called while rendering; a mutation is a side effect and may "
                           "only run in a handler or an effect",
                       call.span, "move the call into an event handler or `useEffect`");
            return;
        }
        const std::size_t given = call.operands.size() - 1;
        if (given != mutation.params.size()) {
            std::string declared;
            for (const auto& [name, type] : mutation.params) {
                declared += (declared.empty() ? "" : ", ") + name + ": " + type;
            }
            ctx_.error(kMethod,
                       "`" + text + "` takes " + std::to_string(mutation.params.size()) +
                           " argument(s), not " + std::to_string(given),
                       call.span,
                       "`" + mutation.method + "` declares (" +
                           (declared.empty() ? std::string("no parameters") : declared) + ")");
        }
    }

    static std::string params_text(const services::ManifestMethod& method) {
        std::string text;
        for (const services::ManifestParam& param : method.params) {
            text += (text.empty() ? "" : ", ") + param.name + ": " + param.type;
        }
        return text;
    }

    Context& ctx_;
    std::vector<const Expr*> awaited_;
    std::vector<const Expr*> chained_;
    std::vector<const Expr*> task_calls_;
    bool async_arrow_ = false;
};

// Records one accepted `useService` binding.
void add_service_use(Context& ctx, const jsx::Statement& statement, std::size_t index,
                     const std::string& service, const services::ManifestService* decl) {
    ServiceUseInfo info;
    info.statement = index;
    info.name = statement.names.front();
    info.service = service;
    info.decl = decl;
    info.span = statement.span;
    // The binding is a hook symbol so a statement that uses it before this one is an order
    // error, and it has no IR expression: its only use is a method call.
    add_symbol(ctx, info.name, SymbolKind::Service, statement.span, index);
    ctx.out.service_uses.push_back(std::move(info));
}

} // namespace

void check_services(Context& ctx) {
    const auto& body = ctx.item.body;
    for (std::size_t index = 0; index < body.size(); ++index) {
        const jsx::Statement& statement = body[index];
        if (!statement.init || callee_name(*statement.init) != "useService") {
            continue;
        }
        const Expr& call = *statement.init;
        const std::string_view shape = "write `const nav = useService<Navigator>();`";
        const bool form_ok = statement.kind == jsx::StatementKind::Const &&
                             !statement.array_pattern && statement.names.size() == 1 &&
                             call.operands.size() == 1 && call.type_args.size() == 1 &&
                             call.type_args[0] != nullptr;
        if (!form_ok) {
            ctx.error(kForm, "`useService` is not written in its accepted form", statement.span,
                      std::string(shape));
            continue;
        }
        const jsx::TypeNode& type = *call.type_args[0];
        if (type.kind != jsx::TypeKind::Name || !type.children.empty() || type.text.empty()) {
            ctx.error(kUnknown,
                      "`useService` takes the name of a service interface from `ui/services.json`, "
                      "not a concrete class, a string or a variable",
                      statement.span, std::string(shape));
            continue;
        }
        // The shims' interfaces are always visible; a manifest entry of the same name wins.
        const services::ManifestService* builtin = services::find_builtin_service(type.text);
        const services::ManifestService* listed =
            ctx.services == nullptr ? nullptr : ctx.services->find_name(type.text);
        if (listed == nullptr && ctx.store_services != nullptr) {
            const auto store =
                std::ranges::find(*ctx.store_services, type.text, &services::ManifestService::name);
            if (store != ctx.store_services->end()) {
                add_service_use(ctx, statement, index, type.text, &*store);
                continue;
            }
        }
        if (listed == nullptr && builtin != nullptr) {
            add_service_use(ctx, statement, index, type.text, builtin);
            continue;
        }
        if (ctx.services == nullptr || ctx.services->services.empty()) {
            // Issue #1559 step 3: a provider the app manifest does not declare is a compile error
            // that names the hook, the provider and the entry to add, like
            // TESSERA_BEHAVIOR_TARGET_UNUSED names what is missing. The manifest is the app's
            // `ui/services.json` (docs/specs/services-manifest-v1.md), the one place a provider is
            // registered.
            ctx.error(kUnknown,
                      "`useService<" + type.text + ">` provider `" + type.text +
                          "` is missing: this project has no `ui/services.json`",
                      statement.span,
                      "create `ui/services.json` with `{ \"version\": 1, \"services\": [ { " +
                          service_entry(type.text) + " } ] }`");
            continue;
        }
        const services::ManifestService* decl = listed;
        if (decl == nullptr) {
            ctx.error(kUnknown,
                      "`useService<" + type.text + ">` provider `" + type.text +
                          "` is missing from `ui/services.json`",
                      statement.span,
                      "add `{ " + service_entry(type.text) +
                          " }` to `services` in `ui/services.json`");
            continue;
        }
        add_service_use(ctx, statement, index, type.text, decl);
    }
}

void check_service_calls(Context& ctx) {
    if (ctx.out.service_uses.empty()) {
        return;
    }
    CallScanner scanner(ctx);
    const auto& body = ctx.item.body;
    for (std::size_t index = 0; index < body.size(); ++index) {
        const jsx::Statement& statement = body[index];
        if (!statement.init || callee_name(*statement.init) == "useService" ||
            is_observable_call(*statement.init)) {
            continue; // `useObservable(nav.route)` names a member as a value; observable.cpp checks
                      // it
        }
        scanner.scan(*statement.init, false);
    }
    if (ctx.item.returned) {
        scanner.scan_jsx(*ctx.item.returned);
    }
}

bool is_service_call(const Context& ctx, const Expr& expr) {
    const ServiceUseInfo* use = service_receiver(ctx.out, expr);
    if (use == nullptr) {
        return false;
    }
    return use->decl->find_method(expr.operands[0]->text) != nullptr;
}

} // namespace tessera::compiler::rules
