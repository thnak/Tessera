// SPDX-License-Identifier: MIT

// The hook-call half of the zustand `create` shim (docs/specs/store-i18n-shims-v1.md section 3,
// issue #1045): rewrites a component's `useCart(selector)` into `useService`, `useObservable` and
// service calls. The declaration half is shim_store.cpp.

#include "shim_store.hpp"
#include "shim_store_util.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";

class HookRewriter {
public:
    HookRewriter(const std::vector<ImportedStore>& stores, DiagnosticSink& sink)
        : stores_(stores),
          sink_(sink) {}

    void component(ModuleItem& item) {
        taken_.clear();
        for (const Statement& statement : item.body) {
            taken_.insert(statement.names.begin(), statement.names.end());
        }
        uses_.assign(stores_.size(), Use{});
        actions_.clear();
        std::vector<Statement> out;
        out.reserve(item.body.size() + 2);
        for (Statement& statement : item.body) {
            const ImportedStore* store = hook_store(statement.init.get());
            if (store != nullptr && rewrite(*store, statement, out)) {
                continue; // an action binding: its calls are rewritten below
            }
            out.push_back(std::move(statement));
        }
        item.body = std::move(out);
        if (!actions_.empty()) {
            for (Statement& statement : item.body) {
                if (statement.init) {
                    rewrite_actions(statement.init);
                }
            }
            if (item.returned) {
                rewrite_actions(*item.returned);
            }
        }
        reject_leftovers(item.body, item.returned.get());
    }

    void custom_hook(const ModuleItem& item) {
        reject_leftovers(item.body, nullptr);
    }

private:
    struct Use {
        std::string service;
        std::string state;
    };
    struct BoundAction {
        std::string service;
        const StoreAction* action = nullptr;
    };

    [[nodiscard]] const ImportedStore* hook_store(const Expr* expr) const {
        if (expr == nullptr || expr->kind != ExprKind::Call || expr->operands.empty() ||
            !expr->operands[0] || expr->operands[0]->kind != ExprKind::Identifier) {
            return nullptr;
        }
        for (const ImportedStore& store : stores_) {
            if (store.hook == expr->operands[0]->text) {
                return &store;
            }
        }
        return nullptr;
    }

    [[nodiscard]] std::string fresh(std::string name) {
        while (!taken_.insert(name).second) {
            name += "_";
        }
        return name;
    }

    // The field path of `(s) => s.a.b`, or empty after reporting.
    [[nodiscard]] std::vector<std::string> selector_path(const ImportedStore& store,
                                                         const Expr& call) {
        const std::string hint = "write `const count = " + store.hook + "((s) => s.count);`";
        const Expr* selector = call.operands.size() == 2 ? call.operands[1].get() : nullptr;
        if (selector == nullptr || selector->kind != ExprKind::Arrow ||
            selector->params.size() != 1 || selector->arrow_block_body ||
            selector->operands.size() != 1) {
            sink_.error(kForm,
                        "`" + excerpt(store.hook) +
                            "` takes one selector `(s) => s.field`; the whole "
                            "state is not selectable",
                        call.span, hint);
            return {};
        }
        std::vector<std::string> path;
        const Expr* at = selector->operands[0].get();
        while (at != nullptr && at->kind == ExprKind::Member && at->text != "[]" &&
               at->operands.size() == 1) {
            path.push_back(at->text);
            at = at->operands[0].get();
        }
        if (!is_identifier(at, selector->params[0]) || path.empty()) {
            sink_.error(kForm,
                        "the selector of `" + excerpt(store.hook) +
                            "` is a field path of its parameter",
                        selector->span, hint);
            return {};
        }
        std::ranges::reverse(path);
        return path;
    }

    // True when the statement binds an action and is dropped.
    bool rewrite(const ImportedStore& ref, Statement& statement, std::vector<Statement>& out) {
        const StoreDecl& store = *ref.decl;
        Expr& call = *statement.init;
        const bool plain = statement.kind == StatementKind::Const && !statement.array_pattern &&
                           statement.object_pattern.empty() && statement.names.size() == 1;
        if (!plain) {
            sink_.error(kForm, "`" + excerpt(ref.hook) + "` is bound to one const", statement.span,
                        "write `const count = " + ref.hook + "((s) => s.count);`");
            return false;
        }
        const std::vector<std::string> path = selector_path(ref, call);
        if (path.empty()) {
            return false;
        }
        const StoreAction* action = store.find_action(path[0]);
        if (action == nullptr && store.find_field(path[0]) == nullptr) {
            sink_.error(kForm,
                        "store `" + excerpt(store.name) + "` has no field or action `" +
                            excerpt(path[0]) + "`",
                        call.span, "the state record of the store declares its fields");
            return false;
        }
        if (action != nullptr && path.size() != 1) {
            sink_.error(kForm, "an action is selected whole, `(s) => s." + excerpt(path[0]) + "`",
                        call.span);
            return false;
        }
        const std::size_t index = static_cast<std::size_t>(&ref - stores_.data());
        Use& use = uses_[index];
        const Span span = statement.span;
        if (use.service.empty()) {
            use.service =
                fresh("store_" + lower_first(store.name.substr(0, store.name.size() - 5)));
            auto hook = make_call(make_ident("useService", span), span);
            auto type = std::make_unique<TypeNode>();
            type->kind = TypeKind::Name;
            type->span = span;
            type->text = store.name;
            hook->type_args.push_back(std::move(type));
            out.push_back(make_const(use.service, std::move(hook), span));
        }
        if (action != nullptr) {
            actions_[statement.names.front()] = BoundAction{use.service, action};
            return true;
        }
        if (use.state.empty()) {
            use.state = fresh(use.service + "_state");
            auto hook = make_call(make_ident("useObservable", span), span);
            hook->operands.push_back(make_member(make_ident(use.service, span), "state", span));
            out.push_back(make_const(use.state, std::move(hook), span));
        }
        ExprPtr read = make_ident(use.state, span);
        for (const std::string& field : path) {
            read = make_member(std::move(read), field, span);
        }
        statement.init = std::move(read);
        return false;
    }

    [[nodiscard]] static std::string lower_first(std::string name) {
        if (!name.empty()) {
            name[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(name[0])));
        }
        return name;
    }

    // `add(2)` becomes `store_cart.add(2)`, and a bare `onClick={add}` of a parameterless action
    // becomes `() => store_cart.add()`: the subset's handler bodies call setters and service
    // methods, never another handler const.
    void rewrite_actions(JsxNode& node) {
        for (JsxAttribute& attribute : node.attributes) {
            if (attribute.expr) {
                rewrite_actions(attribute.expr);
            }
        }
        for (JsxPtr& child : node.children) {
            if (child) {
                rewrite_actions(*child);
            }
        }
        if (node.expr) {
            rewrite_actions(node.expr);
        }
    }

    void rewrite_actions(ExprPtr& slot) {
        Expr& expr = *slot;
        if (expr.kind == ExprKind::Identifier) {
            const auto bound = actions_.find(expr.text);
            if (bound == actions_.end()) {
                return;
            }
            if (!bound->second.action->params.empty()) {
                sink_.error(kForm,
                            "the action `" + excerpt(expr.text) +
                                "` takes arguments: call it, not pass it",
                            expr.span, "write `() => " + excerpt(expr.text) + "(value)`");
                return;
            }
            auto call = make_call(make_member(make_ident(bound->second.service, expr.span),
                                              bound->second.action->name, expr.span),
                                  expr.span);
            auto arrow = std::make_unique<Expr>();
            arrow->kind = ExprKind::Arrow;
            arrow->span = expr.span;
            arrow->height = call->height + 1;
            arrow->operands.push_back(std::move(call));
            slot = std::move(arrow);
            return;
        }
        std::size_t first = 0;
        if (expr.kind == ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
            expr.operands[0]->kind == ExprKind::Identifier) {
            const auto bound = actions_.find(expr.operands[0]->text);
            if (bound != actions_.end()) {
                const Span span = expr.operands[0]->span;
                expr.operands[0] = make_member(make_ident(bound->second.service, span),
                                               bound->second.action->name, span);
            }
            first = 1;
        }
        for (std::size_t i = first; i < expr.operands.size(); ++i) {
            if (expr.operands[i]) {
                rewrite_actions(expr.operands[i]);
            }
        }
        for (ObjectProperty& property : expr.properties) {
            if (property.value) {
                rewrite_actions(property.value);
            }
        }
        if (expr.spread_base) {
            rewrite_actions(expr.spread_base);
        }
        for (ExprPtr& part : expr.spread_parts) {
            if (part) {
                rewrite_actions(part);
            }
        }
        if (expr.jsx) {
            rewrite_actions(*expr.jsx);
        }
    }

    // Any mention of a store hook the rewrite did not consume (called in render, in a handler or
    // passed around) is outside the accepted form.
    void reject_leftovers(const std::vector<Statement>& body, const JsxNode* returned) {
        std::set<std::string> reported;
        const auto check = [&](const Expr& expr) {
            if (expr.kind == ExprKind::Identifier && hook_store_name(expr.text) &&
                reported.insert(expr.text).second) {
                sink_.error(kForm,
                            "`" + excerpt(expr.text) + "` is called as `const x = " +
                                excerpt(expr.text) + "((s) => s.field)` at the top of a component",
                            expr.span,
                            "a store hook is not called in a handler, an effect or a custom hook");
            }
        };
        for (const Statement& statement : body) {
            if (statement.init) {
                visit_expr(*statement.init, check);
            }
        }
        if (returned != nullptr) {
            visit_jsx(*returned, check);
        }
    }

    [[nodiscard]] bool hook_store_name(std::string_view name) const {
        return std::ranges::any_of(stores_,
                                   [&](const ImportedStore& store) { return store.hook == name; });
    }

    const std::vector<ImportedStore>& stores_;
    DiagnosticSink& sink_;
    std::set<std::string> taken_;
    std::vector<Use> uses_;
    std::map<std::string, BoundAction> actions_;
};

} // namespace

void rewrite_store_hooks(Module& module, DiagnosticSink& sink) {
    std::vector<ImportedStore> refs;
    refs.reserve(module.stores.size() + module.imported_stores.size());
    for (const StoreDecl& store : module.stores) {
        refs.push_back(ImportedStore{&store, store.hook});
    }
    refs.insert(refs.end(), module.imported_stores.begin(), module.imported_stores.end());
    if (refs.empty()) {
        return;
    }
    HookRewriter rewriter(refs, sink);
    for (ModuleItem& item : module.items) {
        if (item.kind == ItemKind::Component) {
            rewriter.component(item);
        } else if (item.kind == ItemKind::Hook) {
            rewriter.custom_hook(item);
        }
    }
}

} // namespace tessera::compiler::jsx::shim
