// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
#include "shim_search_params.hpp"
#include "shim_walk.hpp"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <map>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";
constexpr std::string_view kService = "tesseraRouterQuery";

bool is_params_call(const Expr& expr, const std::string& local) {
    return expr.kind == ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
           expr.operands[0]->kind == ExprKind::Identifier && expr.operands[0]->text == local;
}

// `key` as an identifier fragment: non-alphanumerics become `_`, and two keys that collapse to the
// same text get a numeric suffix so each keeps its own binding.
std::string binding_name(const std::string& key, std::map<std::string, std::string>& names) {
    const auto found = names.find(key);
    if (found != names.end()) {
        return found->second;
    }
    std::string name = "tesseraQuery_";
    for (const char c : key) {
        name += std::isalnum(static_cast<unsigned char>(c)) != 0 ? c : '_';
    }
    const std::string base = name;
    const auto taken = [&](const std::string& candidate) {
        return std::ranges::any_of(names,
                                   [&](const auto& entry) { return entry.second == candidate; });
    };
    for (std::size_t suffix = 2; taken(name); ++suffix) {
        name = base + "_" + std::to_string(suffix);
    }
    names.emplace(key, name);
    return name;
}

struct Uses {
    const std::string& params;
    const std::string& setter;
    DiagnosticSink& sink;
    std::map<std::string, std::string> names; // literal key -> binding name
    std::vector<std::string> order;           // keys in first-use order

    bool operator()(JsxNode&) const {
        return true;
    }

    bool read(Expr& expr) {
        if (expr.operands.size() != 2 || !expr.operands[1] ||
            expr.operands[1]->kind != ExprKind::String) {
            sink.error(kForm, "`searchParams.get` takes one literal key", expr.span,
                       "write searchParams.get(\"page\"); a computed key has no form");
            return false;
        }
        const std::string key = expr.operands[1]->text;
        if (names.find(key) == names.end()) {
            order.push_back(key);
        }
        const std::string name = binding_name(key, names);
        expr.kind = ExprKind::Identifier;
        expr.text = name;
        expr.operands.clear();
        expr.height = 1;
        return true;
    }

    bool write(Expr& expr) {
        const bool single = expr.operands.size() == 2 && expr.operands[1] &&
                            expr.operands[1]->kind == ExprKind::Object &&
                            expr.operands[1]->properties.size() == 1 &&
                            !expr.operands[1]->spread_base && expr.operands[1]->properties[0].value;
        if (!single) {
            sink.error(kForm, "`setSearchParams` takes an object with exactly one key", expr.span,
                       "write setSearchParams({ page: next }); call it once per key (keys not "
                       "named are kept, an empty string removes one)");
            return false;
        }
        ObjectProperty& property = expr.operands[1]->properties[0];
        const Span span = expr.span;
        std::vector<ExprPtr> args;
        args.push_back(make_string(property.key, span));
        args.push_back(std::move(property.value));
        expr =
            std::move(*make_method_call(std::string(kService), "set_query", std::move(args), span));
        return true;
    }

    bool operator()(Expr& expr) {
        if (expr.kind == ExprKind::Call && !expr.operands.empty() && expr.operands[0]) {
            Expr& callee = *expr.operands[0];
            if (callee.kind == ExprKind::Member && callee.operands.size() == 1 &&
                callee.operands[0] && callee.operands[0]->kind == ExprKind::Identifier &&
                callee.operands[0]->text == params && callee.text == "get") {
                read(expr);
                return false;
            }
            if (!setter.empty() && callee.kind == ExprKind::Identifier && callee.text == setter) {
                return write(expr);
            }
        }
        if (expr.kind == ExprKind::Identifier && (expr.text == params || expr.text == setter)) {
            sink.error(kForm, "the `useSearchParams` result is used in a form outside the shim",
                       expr.span,
                       "only searchParams.get(\"key\") and setSearchParams({ key: value }) have a "
                       "form; has, getAll, toString and the updater function do not");
        }
        return true;
    }
};

void rewrite_component(ModuleItem& item, DiagnosticSink& sink, const std::string& local) {
    for (std::size_t index = 0; index < item.body.size(); ++index) {
        Statement& statement = item.body[index];
        if (!statement.init || !is_params_call(*statement.init, local)) {
            continue;
        }
        const Expr& call = *statement.init;
        const Span span = statement.span;
        const bool plain = statement.kind == StatementKind::Const && statement.array_pattern &&
                           !statement.names.empty() && statement.names.size() <= 2 &&
                           call.operands.size() == 1 && call.type_args.empty();
        if (!plain) {
            sink.error(kForm, "`useSearchParams` is not written in its accepted form", span,
                       "write `const [searchParams, setSearchParams] = useSearchParams();`; a "
                       "type argument and a default init have no form yet");
            continue;
        }
        const std::string params = statement.names[0];
        const std::string setter = statement.names.size() == 2 ? statement.names[1] : std::string();
        Uses uses{params, setter, sink, {}, {}};
        for (std::size_t rest = index + 1; rest < item.body.size(); ++rest) {
            if (item.body[rest].init) {
                walk_expr(*item.body[rest].init, uses);
            }
        }
        if (item.returned) {
            walk_jsx(*item.returned, uses);
        }
        std::vector<Statement> replacement;
        replacement.push_back(make_router_service_binding(std::string(kService), span));
        for (const std::string& key : uses.order) {
            replacement.push_back(make_keyed_observable_read(uses.names[key], std::string(kService),
                                                             "query", key, span));
        }
        item.body.erase(item.body.begin() + static_cast<std::ptrdiff_t>(index));
        item.body.insert(item.body.begin() + static_cast<std::ptrdiff_t>(index),
                         std::make_move_iterator(replacement.begin()),
                         std::make_move_iterator(replacement.end()));
        index += replacement.size() - 1;
    }
}

} // namespace

void rewrite_search_params(Module& module, DiagnosticSink& sink, const std::string& local) {
    if (local.empty()) {
        return;
    }
    for (ModuleItem& item : module.items) {
        if (item.kind == ItemKind::Component) {
            rewrite_component(item, sink, local);
        } else if (item.kind == ItemKind::Hook) {
            for (const Statement& statement : item.body) {
                if (statement.init && is_params_call(*statement.init, local)) {
                    sink.error(
                        kForm, "`useSearchParams` is not accepted inside a custom hook",
                        statement.span,
                        "call `useSearchParams` in the component and pass the values to the hook");
                }
            }
        }
    }
}

} // namespace tessera::compiler::jsx::shim
