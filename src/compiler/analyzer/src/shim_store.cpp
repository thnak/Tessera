// SPDX-License-Identifier: MIT

// The zustand `create` shim, front-end half (docs/specs/store-i18n-shims-v1.md section 3, design in
// docs/design/store-i18n-shims.md, issue #1045).
//
//   type Cart = { count: int };
//   const useCart = create<Cart>()((set, get) => ({
//     count: 0,
//     add: (n: int) => set((s) => ({ count: s.count + n })),
//   }));
//
// declares a store: the const item is validated and moved into `Module::stores`. A component's
// `useCart(selector)` becomes the ordinary service constructs the rules, lowering and code
// generation already accept (`useService`, `useObservable`, a handler that calls a service method),
// so no shim reaches the IR.

#include "shim_store.hpp"
#include "shim_store_util.hpp"

#include <algorithm>
#include <cctype>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";
constexpr std::string_view kCreateShape =
    "write `const useCart = create<Cart>()((set, get) => ({ count: 0, add: () => set((s) => "
    "({ count: s.count + 1 })) }));`";

bool is_plain_type(const TypeNode* type) {
    return type != nullptr && type->kind == TypeKind::Name && type->children.empty() &&
           !type->text.empty();
}

// `useCart` -> `CartStore`; empty when the name is not `use` followed by an upper-case letter.
std::string store_name_of(std::string_view hook) {
    if (hook.size() < 4 || hook.substr(0, 3) != "use" ||
        std::isupper(static_cast<unsigned char>(hook[3])) == 0) {
        return {};
    }
    return std::string(hook.substr(3)) + "Store";
}

// A literal initial value: a scalar, a negative number, or an array/object of them.
bool is_literal(const Expr& expr) {
    switch (expr.kind) {
    case ExprKind::Number:
    case ExprKind::String:
    case ExprKind::Boolean:
    case ExprKind::Null:
        return true;
    case ExprKind::Unary:
        return expr.text == "-" && expr.operands.size() == 1 && expr.operands[0] &&
               expr.operands[0]->kind == ExprKind::Number;
    case ExprKind::Array:
        return std::ranges::all_of(expr.operands,
                                   [](const ExprPtr& e) { return e && is_literal(*e); });
    case ExprKind::Object:
        return expr.spread_base == nullptr &&
               std::ranges::all_of(expr.properties, [](const ObjectProperty& p) {
                   return p.value && is_literal(*p.value);
               });
    default:
        return false;
    }
}

class Extractor {
public:
    Extractor(Module& module, std::string_view create_local, DiagnosticSink& sink)
        : module_(module),
          create_(create_local),
          sink_(sink) {}

    void run() {
        std::vector<StoreDecl> found;
        std::erase_if(module_.items, [&](ModuleItem& item) {
            if (item.kind != ItemKind::Const || !item.init || !calls_create(*item.init)) {
                return false;
            }
            if (StoreDecl decl; extract(item, decl)) {
                found.push_back(std::move(decl));
            }
            return true;
        });
        for (StoreDecl& decl : found) {
            module_.stores.push_back(std::move(decl));
        }
    }

private:
    [[nodiscard]] bool calls_create(const Expr& expr) const {
        const Expr* at = &expr;
        while (at->kind == ExprKind::Call && !at->operands.empty() && at->operands[0]) {
            if (is_identifier(at->operands[0].get(), create_)) {
                return true;
            }
            at = at->operands[0].get();
        }
        return false;
    }

    void form(std::string message, Span span, std::string_view hint = kCreateShape) {
        sink_.error(kForm, std::move(message), span, std::string(hint));
    }

    [[nodiscard]] bool declares_record(std::string_view type) const {
        return std::ranges::any_of(module_.items, [&](const ModuleItem& item) {
            return item.kind == ItemKind::TypeAlias && item.name == type && item.type &&
                   item.type->kind == TypeKind::Object;
        });
    }

    bool extract(const ModuleItem& item, StoreDecl& decl) {
        const Expr& outer = *item.init;
        decl.span = item.span;
        decl.hook = item.name;
        decl.name = store_name_of(item.name);
        if (decl.name.empty()) {
            form("a store hook is named `use` and a capital letter, as `useCart`", item.name_span,
                 "rename the const, as `useCart`");
            return false;
        }
        const Expr* inner = outer.operands.empty() ? nullptr : outer.operands[0].get();
        if (outer.operands.size() != 2 || !outer.type_args.empty() || inner == nullptr ||
            inner->kind != ExprKind::Call || inner->operands.size() != 1 ||
            !is_identifier(inner->operands[0].get(), create_) || inner->type_args.size() != 1) {
            form("`create` is accepted only in the curried form `create<State>()(initializer)`",
                 outer.span);
            return false;
        }
        if (!is_plain_type(inner->type_args[0].get()) ||
            !declares_record(inner->type_args[0]->text)) {
            form("the type argument of `create` is a record type declared in this file",
                 inner->span, "declare `type Cart = { count: int };` and write `create<Cart>()`");
            return false;
        }
        decl.state_type = inner->type_args[0]->text;
        const Expr& arrow = *outer.operands[1];
        if (arrow.kind != ExprKind::Arrow || arrow.params.size() > 2) {
            form("the initializer of `create` is an arrow function `(set, get) => ({ ... })`",
                 arrow.span);
            return false;
        }
        if (!arrow.params.empty()) {
            decl.set_name = arrow.params[0];
        }
        if (arrow.params.size() == 2) {
            decl.get_name = arrow.params[1];
        }
        const Expr* object = initializer_object(arrow);
        if (object == nullptr) {
            form("the initializer of `create` returns one object literal of fields and actions",
                 arrow.span);
            return false;
        }
        return read_members(*object, decl);
    }

    [[nodiscard]] static const Expr* initializer_object(const Expr& arrow) {
        const Expr* body = nullptr;
        if (!arrow.arrow_block_body) {
            body = arrow.operands.size() == 1 ? arrow.operands[0].get() : nullptr;
        } else if (arrow.operands.size() == 1 && arrow.operands[0] &&
                   arrow.operands[0]->kind == ExprKind::Return &&
                   arrow.operands[0]->operands.size() == 1) {
            body = arrow.operands[0]->operands[0].get();
        }
        return body != nullptr && body->kind == ExprKind::Object && body->spread_base == nullptr
                   ? body
                   : nullptr;
    }

    bool read_members(const Expr& object, StoreDecl& decl) {
        bool ok = true;
        std::set<std::string> seen;
        decl.initial = std::make_unique<Expr>();
        decl.initial->kind = ExprKind::Object;
        decl.initial->span = object.span;
        for (const ObjectProperty& property : object.properties) {
            if (!property.value || !seen.insert(property.key).second) {
                form("a store field is declared once: `" + excerpt(property.key) + "`",
                     property.key_span);
                ok = false;
            } else if (property.value->kind == ExprKind::Arrow) {
                ok = read_action(property, decl) && ok;
            } else if (!is_literal(*property.value)) {
                form("the initial value of `" + excerpt(property.key) +
                         "` is a literal; compute values in an action",
                     property.value->span, "write `" + excerpt(property.key) + ": 0`");
                ok = false;
            } else {
                StoreField field;
                field.name = property.key;
                field.span = property.key_span;
                decl.fields.push_back(std::move(field));
                ObjectProperty moved;
                moved.key = property.key;
                moved.key_is_string = property.key_is_string;
                moved.key_span = property.key_span;
                moved.value = std::make_unique<Expr>(std::move(*property.value));
                decl.initial->height = std::max(decl.initial->height, moved.value->height + 1);
                decl.initial->properties.push_back(std::move(moved));
            }
        }
        return ok;
    }

    bool read_action(const ObjectProperty& property, StoreDecl& decl) {
        Expr& arrow = *property.value;
        StoreAction action;
        action.name = property.key;
        action.span = property.key_span;
        for (std::size_t i = 0; i < arrow.params.size(); ++i) {
            const TypeNode* type =
                i < arrow.param_types.size() ? arrow.param_types[i].get() : nullptr;
            if (!is_plain_type(type)) {
                form("each parameter of the action `" + excerpt(property.key) +
                         "` has a plain type annotation",
                     arrow.span, "write `" + excerpt(property.key) + ": (n: int) => ...`");
                return false;
            }
            action.params.push_back(arrow.params[i]);
            // `boolean` is the TypeScript spelling of the IR `bool`, as `useState<boolean>`
            // accepts.
            action.param_types.push_back(type->text == "boolean" ? std::string("bool")
                                                                 : type->text);
        }
        if (!check_action_body(arrow, decl)) {
            return false;
        }
        action.body = std::make_unique<Expr>(std::move(arrow));
        collect_sets(action, decl);
        decl.actions.push_back(std::move(action));
        return true;
    }

    // Records each `set` of a validated body and replaces its `get()` calls (the lowering resolves
    // the state through one name, whatever the author called the callback parameter).
    void collect_sets(StoreAction& action, const StoreDecl& decl) {
        const Expr& arrow = *action.body;
        std::vector<const Expr*> statements;
        if (arrow.arrow_block_body) {
            for (const ExprPtr& statement : arrow.operands) {
                statements.push_back(statement.get());
            }
        } else if (!arrow.operands.empty()) {
            statements.push_back(arrow.operands[0].get());
        }
        for (const Expr* statement : statements) {
            const Expr& partial = *statement->operands[1];
            StoreSet set;
            if (partial.kind == ExprKind::Arrow) {
                set.state_name = partial.params.empty() ? std::string() : partial.params[0];
            }
            // The statements are children of the body, which this call owns, so the const view
            // validated above is safe to mutate here.
            Expr* object = const_cast<Expr*>(
                partial.kind == ExprKind::Arrow ? initializer_object(partial) : &partial);
            for (ObjectProperty& property : object->properties) {
                rewrite_get(property.value, decl.get_name);
            }
            set.partial = object;
            action.sets.push_back(std::move(set));
        }
    }

    static void rewrite_get(ExprPtr& expr, std::string_view get_name) {
        if (!expr) {
            return;
        }
        if (expr->kind == ExprKind::Call && expr->operands.size() == 1 &&
            is_identifier(expr->operands[0].get(), get_name)) {
            expr = make_ident(std::string(kStoreStateName), expr->span);
            return;
        }
        for (ExprPtr& operand : expr->operands) {
            rewrite_get(operand, get_name);
        }
        for (ObjectProperty& property : expr->properties) {
            rewrite_get(property.value, get_name);
        }
    }

    // An action body is a sequence of `set(partial)` / `set((s) => partial)` calls whose partials
    // read the state and the parameters, and may call `get()`: nothing else, so the generated C++
    // service needs no general statement emitter.
    bool check_action_body(const Expr& arrow, const StoreDecl& decl) {
        std::vector<const Expr*> statements;
        if (arrow.arrow_block_body) {
            for (const ExprPtr& statement : arrow.operands) {
                statements.push_back(statement.get());
            }
        } else if (!arrow.operands.empty()) {
            statements.push_back(arrow.operands[0].get());
        }
        if (statements.empty()) {
            form("an action calls `set` at least once", arrow.span);
            return false;
        }
        for (const Expr* statement : statements) {
            if (statement == nullptr || statement->kind != ExprKind::Call ||
                statement->operands.size() != 2 ||
                !is_identifier(statement->operands[0].get(), decl.set_name)) {
                form("an action body is a sequence of `" + decl.set_name + "(...)` calls",
                     statement != nullptr ? statement->span : arrow.span,
                     "effects belong to a service method called from a handler, not to a store");
                return false;
            }
            if (!check_partial(*statement->operands[1], decl)) {
                return false;
            }
        }
        return true;
    }

    bool check_partial(const Expr& partial, const StoreDecl& decl) {
        const Expr* object = &partial;
        if (partial.kind == ExprKind::Arrow) {
            object = partial.params.size() <= 1 ? initializer_object(partial) : nullptr;
        }
        if (object == nullptr || object->kind != ExprKind::Object || object->spread_base) {
            form("`" + decl.set_name + "` takes an object literal or `(s) => ({ ... })`",
                 partial.span);
            return false;
        }
        bool ok = true;
        for (const ObjectProperty& property : object->properties) {
            if (property.value) {
                visit_expr(*property.value, [&](const Expr& expr) {
                    if (ok && (expr.kind == ExprKind::Jsx || expr.kind == ExprKind::Arrow ||
                               (expr.kind == ExprKind::Call &&
                                !(is_identifier(expr.operands[0].get(), decl.get_name) &&
                                  expr.operands.size() == 1)))) {
                        form("a `" + decl.set_name + "` value reads state and parameters; only `" +
                                 decl.get_name + "()` may be called",
                             expr.span);
                        ok = false;
                    }
                });
            }
        }
        return ok;
    }

    Module& module_;
    std::string create_;
    DiagnosticSink& sink_;
};

} // namespace

void extract_stores(Module& module, std::string_view create_local, DiagnosticSink& sink) {
    Extractor(module, create_local, sink).run();
}

} // namespace tessera::compiler::jsx::shim
