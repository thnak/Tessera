// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
#include "shim_i18n.hpp"
#include "shim_i18n_message.hpp"
#include "shim_table.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <set>
#include <string>
#include <utility>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";
constexpr std::string_view kServiceName = "i18nLocaleService";
constexpr std::string_view kEpochName = "i18nLocaleEpoch";
constexpr std::string_view kLanguageName = "i18nLocaleLanguage";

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

// `const <name> = <init>;` as the parser would have produced it.
Statement const_statement(std::string name, ExprPtr init, const Span& span) {
    Statement statement;
    statement.kind = StatementKind::Const;
    statement.span = span;
    statement.names.push_back(std::move(name));
    statement.init = std::move(init);
    return statement;
}

class I18nPass {
public:
    I18nPass(Module& module, DiagnosticSink& sink, const I18nLocals& locals,
             const std::set<std::string>* catalog, std::set<std::string>* used,
             std::map<std::string, std::string>* defaulted)
        : module_(module),
          sink_(sink),
          locals_(locals),
          catalog_(catalog),
          used_(used),
          defaulted_(defaulted) {}

    void run() {
        for (ModuleItem& item : module_.items) {
            if (item.kind == ItemKind::Component) {
                rewrite_component(item);
            } else if (item.kind == ItemKind::Hook) {
                reject_in_hook(item);
            }
        }
    }

private:
    [[nodiscard]] bool is_i18n_name(std::string_view name) const {
        return !name.empty() &&
               (name == locals_.use_translation || name == locals_.t ||
                name == locals_.change_language || t_names_.count(std::string(name)) != 0 ||
                i18n_names_.count(std::string(name)) != 0);
    }

    [[nodiscard]] bool mentions(const Expr& expr) const {
        if (expr.kind == ExprKind::Identifier && is_i18n_name(expr.text)) {
            return true;
        }
        // `std::ranges::any_of`, not `std::any_of`: libstdc++ 15's `std::any_of` goes through
        // `__find_if` in <bits/stl_algobase.h>, which carries `#pragma GCC unroll 4`, and clang
        // reports the unroll pass as failed on this instantiation (-Wpass-failed, promoted by
        // -Werror). The ranges overload does not share that implementation, so the warning stays
        // fixed here instead of a global `-Wno-pass-failed` that would hide a future real one.
        const auto any_child = [&](const ExprPtr& child) { return child && mentions(*child); };
        return std::ranges::any_of(expr.operands, any_child) ||
               std::ranges::any_of(expr.properties, [&](const ObjectProperty& property) {
                   return any_child(property.value);
               });
    }

    void reject_in_hook(const ModuleItem& item) {
        for (const Statement& statement : item.body) {
            if (statement.init && mentions(*statement.init)) {
                sink_.error(kForm, "the i18n shim is not accepted inside a custom hook",
                            statement.span,
                            "call `useTranslation` in the component and pass the text to the hook");
            }
        }
    }

    [[nodiscard]] bool is_use_translation(const Expr& expr) const {
        return !locals_.use_translation.empty() && expr.kind == ExprKind::Call &&
               !expr.operands.empty() && expr.operands[0] &&
               expr.operands[0]->kind == ExprKind::Identifier &&
               expr.operands[0]->text == locals_.use_translation;
    }

    void rewrite_component(ModuleItem& item) {
        t_names_.clear();
        i18n_names_.clear();
        if (!locals_.t.empty()) {
            t_names_.insert(locals_.t);
        }
        uses_message_ = false;
        uses_change_ = false;
        uses_action_message_ = false;
        uses_language_ = false;
        default_ns_.clear();
        item_ = &item;
        bool bound = false;
        std::vector<Statement> kept;
        kept.reserve(item.body.size());
        for (Statement& statement : item.body) {
            if (!statement.init || !is_use_translation(*statement.init)) {
                kept.push_back(std::move(statement));
                continue;
            }
            const Expr& call = *statement.init;
            const bool plain = statement.kind == StatementKind::Const && !statement.array_pattern &&
                               pattern_ok(statement) && call.operands.size() <= 2 &&
                               call.type_args.empty() && !bound;
            if (!plain) {
                sink_.error(kForm, "`useTranslation` is not written in its accepted form",
                            statement.span,
                            "write `const { t, i18n } = useTranslation();` once (either name may "
                            "be left out), with an optional namespace literal or array of them");
                continue;
            }
            if (call.operands.size() == 2 && !read_namespace(*call.operands[1])) {
                continue;
            }
            bound = true;
            for (const auto& entry : statement.object_pattern) {
                (entry.key == "t" ? t_names_ : i18n_names_).insert(entry.local);
            }
            item_span_ = statement.span;
        }
        item.body = std::move(kept);
        if (t_names_.empty() && i18n_names_.empty() && locals_.change_language.empty()) {
            return;
        }
        if (item_span_.length == 0) {
            item_span_ = item.name_span;
        }
        for (Statement& statement : item.body) {
            if (statement.init) {
                rewrite_expr(*statement.init, false);
            }
            std::erase_if(statement.memo_deps, [this](const DependencyName& dependency) {
                return is_i18n_name(dependency.name);
            });
        }
        if (item.returned) {
            rewrite_jsx(*item.returned);
        }
        insert_prelude(item);
        item_span_ = {};
    }

    // `{ t }`, `{ i18n }` or `{ t, i18n }`: the two members the shim covers, each at most once.
    [[nodiscard]] static bool pattern_ok(const Statement& statement) {
        const auto& pattern = statement.object_pattern;
        if (pattern.empty() || pattern.size() > 2) {
            return false;
        }
        return std::all_of(
                   pattern.begin(), pattern.end(),
                   [](const auto& entry) { return entry.key == "t" || entry.key == "i18n"; }) &&
               (pattern.size() == 1 || pattern[0].key != pattern[1].key);
    }

    void insert_prelude(ModuleItem& item) {
        if (!uses_message_ && !uses_change_ && !uses_action_message_ && !uses_language_) {
            return;
        }
        std::vector<Statement> prelude;
        auto service = call_of("useService", item_span_);
        auto type = std::make_unique<TypeNode>();
        type->kind = TypeKind::Name;
        type->span = item_span_;
        type->text = "LocaleService";
        service->type_args.push_back(std::move(type));
        prelude.push_back(
            const_statement(std::string(kServiceName), std::move(service), item_span_));
        if (uses_message_) {
            auto member = std::make_unique<Expr>();
            member->kind = ExprKind::Member;
            member->span = item_span_;
            member->height = 2;
            member->text = "epoch_changed";
            member->operands.push_back(identifier(std::string(kServiceName), item_span_));
            auto observe = call_of("useObservable", item_span_);
            observe->operands.push_back(std::move(member));
            prelude.push_back(
                const_statement(std::string(kEpochName), std::move(observe), item_span_));
        }
        if (uses_language_) {
            auto member = std::make_unique<Expr>();
            member->kind = ExprKind::Member;
            member->span = item_span_;
            member->height = 2;
            member->text = "language_changed";
            member->operands.push_back(identifier(std::string(kServiceName), item_span_));
            auto observe = call_of("useObservable", item_span_);
            observe->operands.push_back(std::move(member));
            prelude.push_back(
                const_statement(std::string(kLanguageName), std::move(observe), item_span_));
        }
        item.body.insert(item.body.begin(), std::make_move_iterator(prelude.begin()),
                         std::make_move_iterator(prelude.end()));
    }

    void rewrite_jsx(JsxNode& node) {
        for (JsxAttribute& attribute : node.attributes) {
            if (attribute.expr) {
                rewrite_expr(*attribute.expr, false);
            }
        }
        for (JsxPtr& child : node.children) {
            if (child) {
                rewrite_jsx(*child);
            }
        }
        if (node.expr) {
            rewrite_expr(*node.expr, false);
        }
    }

    // `t` and `changeLanguage` are stable in react-i18next and lint rules ask for them in a
    // dependency list; here they are not values, so they leave the list.
    void drop_dependencies(Expr& effect) {
        if (effect.operands.size() < 3 || !effect.operands.back() ||
            effect.operands.back()->kind != ExprKind::Array) {
            return;
        }
        std::erase_if(effect.operands.back()->operands, [this](const ExprPtr& element) {
            return element && element->kind == ExprKind::Identifier && is_i18n_name(element->text);
        });
    }

    void rewrite_children(Expr& expr, bool in_arrow, std::size_t first) {
        for (std::size_t i = first; i < expr.operands.size(); ++i) {
            if (expr.operands[i]) {
                rewrite_expr(*expr.operands[i], in_arrow);
            }
        }
        for (ObjectProperty& property : expr.properties) {
            if (property.value) {
                rewrite_expr(*property.value, in_arrow);
            }
        }
        if (expr.spread_base) {
            rewrite_expr(*expr.spread_base, in_arrow);
        }
        for (ExprPtr& part : expr.spread_parts) {
            if (part) {
                rewrite_expr(*part, in_arrow);
            }
        }
        if (expr.jsx) {
            rewrite_jsx(*expr.jsx);
        }
    }

    void rewrite_expr(Expr& expr, bool in_arrow) {
        if (expr.kind == ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
            expr.operands[0]->kind == ExprKind::Identifier) {
            const std::string callee = expr.operands[0]->text;
            if (callee == "useEffect" || callee == "useLayoutEffect") {
                drop_dependencies(expr);
            } else if (t_names_.count(callee) != 0) {
                rewrite_children(expr, in_arrow, 1);
                rewrite_message_call(expr, in_arrow);
                return;
            } else if (!locals_.change_language.empty() && callee == locals_.change_language) {
                rewrite_children(expr, in_arrow, 1);
                rewrite_change_call(expr, in_arrow);
                return;
            }
        }
        if (is_i18n_change_call(expr)) {
            rewrite_children(expr, in_arrow, 1);
            rewrite_change_call(expr, in_arrow);
            return;
        }
        if (expr.kind == ExprKind::Member && !expr.operands.empty() && expr.operands[0] &&
            expr.operands[0]->kind == ExprKind::Identifier &&
            i18n_names_.count(expr.operands[0]->text) != 0) {
            if (expr.text == "language") {
                // `i18n.language` reads the service's language observable (#1107).
                ExprPtr language = identifier(std::string(kLanguageName), expr.span);
                expr = std::move(*language);
                uses_language_ = true;
                return;
            }
            sink_.error(kForm,
                        "`" + expr.operands[0]->text + "." + expr.text +
                            "` has no form: the i18n object is only supported as a call of "
                            "`changeLanguage` and as `language`",
                        expr.span,
                        "write `" + expr.operands[0]->text +
                            ".changeLanguage(\"fr\")` in a handler or an effect, `" +
                            expr.operands[0]->text +
                            ".language` for the current tag; show text with `t(\"key\")`");
            return;
        }
        if (expr.kind == ExprKind::Identifier && is_i18n_name(expr.text)) {
            sink_.error(kForm, "`" + expr.text + "` is only supported as a call", expr.span,
                        "write `t(\"key\")` or `changeLanguage(\"fr\")` directly");
            return;
        }
        rewrite_children(expr, in_arrow || expr.kind == ExprKind::Arrow, 0);
    }

    // `i18n.changeLanguage(tag)` for the `i18n` of `useTranslation`.
    [[nodiscard]] bool is_i18n_change_call(const Expr& expr) const {
        if (expr.kind != ExprKind::Call || expr.operands.empty() || !expr.operands[0]) {
            return false;
        }
        const Expr& callee = *expr.operands[0];
        return callee.kind == ExprKind::Member && callee.text == "changeLanguage" &&
               callee.operands.size() == 1 && callee.operands[0] &&
               callee.operands[0]->kind == ExprKind::Identifier &&
               i18n_names_.count(callee.operands[0]->text) != 0;
    }

    // `useTranslation("ns")` / `useTranslation(["ns", "other"])`: the first namespace is the
    // default of `t` in this component. Several are accepted but only the first is read: the
    // fallback across namespaces i18next does has no form (ADR-106).
    [[nodiscard]] bool read_namespace(const Expr& argument) {
        const Expr* first = &argument;
        bool literals = argument.kind == ExprKind::String;
        if (argument.kind == ExprKind::Array && !argument.operands.empty()) {
            literals = std::ranges::all_of(argument.operands, [](const ExprPtr& element) {
                return element && element->kind == ExprKind::String && !element->text.empty();
            });
            first = argument.operands[0].get();
        }
        if (!literals || first->text.empty() || first->text.find(':') != std::string::npos) {
            sink_.error(
                kForm, "the namespace of `useTranslation` is a string literal", argument.span,
                "write `useTranslation(\"common\")` or `useTranslation([\"common\", \"auth\"])`");
            return false;
        }
        default_ns_ = first->text;
        return true;
    }

    void rewrite_message_call(Expr& call, bool in_arrow) {
        const TContext context{module_, *item_, sink_, catalog_, used_, default_ns_, defaulted_};
        if (lower_t_call(context, call, in_arrow)) {
            (in_arrow ? uses_action_message_ : uses_message_) = true;
        }
    }

    void rewrite_change_call(Expr& call, bool in_arrow) {
        if (!in_arrow) {
            sink_.error(kForm, "`changeLanguage` is a service call: handler or effect only",
                        call.span,
                        "call it from an `onClick` handler or a `useEffect`, not while rendering");
            return;
        }
        if (call.operands.size() != 2) {
            sink_.error(kForm, "`changeLanguage` takes one language tag", call.span,
                        "write `changeLanguage(\"fr\")`");
            return;
        }
        auto member = std::make_unique<Expr>();
        member->kind = ExprKind::Member;
        member->span = call.operands[0]->span;
        member->height = call.operands[0]->height + 1;
        member->text = "change_language";
        member->operands.push_back(identifier(std::string(kServiceName), member->span));
        call.operands[0] = std::move(member);
        uses_change_ = true;
    }

    Module& module_;
    DiagnosticSink& sink_;
    const I18nLocals& locals_;
    const std::set<std::string>* catalog_;
    std::set<std::string>* used_;
    std::map<std::string, std::string>* defaulted_;
    std::set<std::string> t_names_;
    std::set<std::string> i18n_names_;
    bool uses_message_ = false;
    bool uses_change_ = false;
    bool uses_action_message_ = false;
    bool uses_language_ = false;
    std::string default_ns_;
    const ModuleItem* item_ = nullptr;
    Span item_span_;
};

} // namespace

void rewrite_i18n(Module& module, DiagnosticSink& sink, const I18nLocals& locals,
                  const std::set<std::string>* catalog, std::set<std::string>* used,
                  std::map<std::string, std::string>* defaulted) {
    if (locals.any()) {
        I18nPass(module, sink, locals, catalog, used, defaulted).run();
    }
}

} // namespace tessera::compiler::jsx::shim
