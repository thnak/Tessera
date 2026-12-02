// SPDX-License-Identifier: MIT

#include "shim_i18n.hpp"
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
constexpr std::string_view kMessageCall = "tesseraMessage";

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

std::size_t edit_distance(std::string_view a, std::string_view b) {
    std::vector<std::size_t> row(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) {
        row[j] = j;
    }
    for (std::size_t i = 1; i <= a.size(); ++i) {
        std::size_t diagonal = row[0];
        row[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const std::size_t above = row[j];
            row[j] =
                std::min({row[j] + 1, row[j - 1] + 1, diagonal + (a[i - 1] == b[j - 1] ? 0 : 1)});
            diagonal = above;
        }
    }
    return row[b.size()];
}

// The (up to three) catalog keys closest to `key`, nearest first, ties in key order.
std::string nearest_keys(const std::set<std::string>& catalog, std::string_view key) {
    std::vector<std::pair<std::size_t, std::string_view>> ranked;
    ranked.reserve(catalog.size());
    for (const std::string& candidate : catalog) {
        ranked.emplace_back(edit_distance(key, candidate), candidate);
    }
    const std::size_t shown = std::min<std::size_t>(3, ranked.size());
    std::partial_sort(ranked.begin(), ranked.begin() + static_cast<std::ptrdiff_t>(shown),
                      ranked.end());
    std::string out;
    for (std::size_t i = 0; i < shown; ++i) {
        out += (i == 0 ? "`" : ", `") + std::string(ranked[i].second) + "`";
    }
    return out;
}

class I18nPass {
public:
    I18nPass(Module& module, DiagnosticSink& sink, const I18nLocals& locals,
             const std::set<std::string>* catalog, std::set<std::string>* used)
        : module_(module),
          sink_(sink),
          locals_(locals),
          catalog_(catalog),
          used_(used) {}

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
                               pattern_ok(statement) && call.operands.size() == 1 &&
                               call.type_args.empty() && !bound;
            if (!plain) {
                sink_.error(kForm, "`useTranslation` is not written in its accepted form",
                            statement.span,
                            "write `const { t, i18n } = useTranslation();` once (either name may "
                            "be left out), with no namespace argument");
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

    // `t("key")` / `t("key", { name, count })`: the key is a literal (so it can be extracted and
    // checked), the values a plain object of scalars. Everything else i18next accepts (a default
    // value, an options object with `ns`, `context`, `returnObjects`) has no form.
    void rewrite_message_call(Expr& call, bool in_arrow) {
        const std::size_t argc = call.operands.size() - 1;
        if (argc == 0 || argc > 2) {
            sink_.error(kForm, "`t` takes a literal key and an optional values object", call.span,
                        "write `t(\"key\")` or `t(\"key\", { name })`");
            return;
        }
        const Expr& key = *call.operands[1];
        if (key.kind != ExprKind::String) {
            sink_.error(kForm, "the key of `t` is a string literal, not an expression", key.span,
                        "a key that cannot be read at build time cannot be extracted or checked");
            return;
        }
        if (key.text.empty() || key.text.find(':') != std::string::npos) {
            sink_.error(kForm,
                        key.text.empty() ? "the key of `t` is empty"
                                         : "a namespace-prefixed key (`ns:key`) has no form",
                        key.span, "catalog keys are flat ids (i18n-v1.md section 2)");
            return;
        }
        if (catalog_ != nullptr && catalog_->count(key.text) == 0) {
            sink_.error(kForm,
                        "the key `" + key.text + "` of `t` is not in the default-locale catalog",
                        key.span,
                        catalog_->empty() ? "the catalog has no keys"
                                          : "nearest keys: " + nearest_keys(*catalog_, key.text));
            return;
        }
        if (argc == 2 && !values_ok(*call.operands[2])) {
            return;
        }
        if (used_ != nullptr) {
            used_->insert(key.text);
        }
        auto message = call_of(std::string(kMessageCall), call.span);
        message->height = call.height;
        message->operands.push_back(std::move(call.operands[1]));
        // A render read depends on the locale epoch (its identifier is the proof). Inside a
        // handler or an effect there is nothing to re-render: the read is one service-side format
        // of the locale at that moment, with no epoch operand (#1106).
        if (!in_arrow) {
            message->operands.push_back(identifier(std::string(kEpochName), call.span));
        }
        if (argc == 2) {
            message->operands.push_back(std::move(call.operands[2]));
        }
        call = std::move(*message);
        (in_arrow ? uses_action_message_ : uses_message_) = true;
    }

    [[nodiscard]] bool values_ok(const Expr& values) {
        if (values.kind != ExprKind::Object || values.spread_base) {
            sink_.error(kForm, "the values of `t` are an object literal", values.span,
                        "write `t(\"key\", { name, count })`");
            return false;
        }
        std::set<std::string> seen;
        for (const ObjectProperty& property : values.properties) {
            const ExprKind kind = property.value ? property.value->kind : ExprKind::Null;
            const bool scalar = kind != ExprKind::Null && kind != ExprKind::Boolean &&
                                kind != ExprKind::Object && kind != ExprKind::Array &&
                                kind != ExprKind::Jsx && kind != ExprKind::Arrow;
            if (property.key.empty() || !seen.insert(property.key).second || !scalar) {
                sink_.error(kForm,
                            "a value of `t` is a number or a string under a unique name (`" +
                                property.key + "`)",
                            property.key_span,
                            "interpolation values are scalars; `count` selects the plural form");
                return false;
            }
        }
        return true;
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
    std::set<std::string> t_names_;
    std::set<std::string> i18n_names_;
    bool uses_message_ = false;
    bool uses_change_ = false;
    bool uses_action_message_ = false;
    bool uses_language_ = false;
    Span item_span_;
};

} // namespace

void rewrite_i18n(Module& module, DiagnosticSink& sink, const I18nLocals& locals,
                  const std::set<std::string>* catalog, std::set<std::string>* used) {
    if (locals.any()) {
        I18nPass(module, sink, locals, catalog, used).run();
    }
}

} // namespace tessera::compiler::jsx::shim
