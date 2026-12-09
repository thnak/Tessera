// SPDX-License-Identifier: MIT

#include "hook_expansion_internal.hpp"
#include "shim_ast_build.hpp"
#include "shim_search_params.hpp"
#include "shim_walk.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";
constexpr std::string_view kService = "tesseraRouterQuery";
constexpr std::size_t kMaxSetKeys = 4;

enum class Kind : std::uint8_t { Untyped, String, Int, Bool };

// What the author declared for one key: a type (type argument) and/or a default (init object).
struct KeySpec {
    Kind kind = Kind::Untyped;
    ExprPtr default_value;
};

bool is_params_call(const Expr& expr, const std::string& local) {
    return expr.kind == ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
           expr.operands[0]->kind == ExprKind::Identifier && expr.operands[0]->text == local;
}

// `key` as an identifier fragment: non-alphanumerics become `_`, and two keys that collapse to the
// same text get a numeric suffix so each keeps its own binding.
std::string binding_name(const std::string& prefix, const std::string& key,
                         std::map<std::string, std::string>& names) {
    const std::string id = prefix + key;
    const auto found = names.find(id);
    if (found != names.end()) {
        return found->second;
    }
    std::string name = prefix;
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
    names.emplace(id, name);
    return name;
}

ExprPtr binary(std::string op, ExprPtr lhs, ExprPtr rhs, const Span& span) {
    std::vector<ExprPtr> operands;
    operands.push_back(std::move(lhs));
    operands.push_back(std::move(rhs));
    return make_operator(ExprKind::Binary, std::move(op), std::move(operands), span);
}

ExprPtr conditional(ExprPtr test, ExprPtr then, ExprPtr otherwise, const Span& span) {
    std::vector<ExprPtr> operands;
    operands.push_back(std::move(test));
    operands.push_back(std::move(then));
    operands.push_back(std::move(otherwise));
    return make_operator(ExprKind::Conditional, "?:", std::move(operands), span);
}

struct Uses {
    const std::string& params;
    const std::string& setter;
    DiagnosticSink& sink;
    std::map<std::string, KeySpec>& specs;
    bool typed;                               // a type argument or a default init was given
    std::map<std::string, std::string> names; // prefix+key -> binding name
    std::vector<std::pair<std::string, std::string>> order; // (prefix, key) in first-use order
    bool failed = false;

    bool operator()(JsxNode&) const {
        return true;
    }

    const std::string& use(const std::string& prefix, const std::string& key) {
        if (names.find(prefix + key) == names.end()) {
            order.emplace_back(prefix, key);
        }
        return names.emplace(prefix + key, binding_name(prefix, key, names)).first->second;
    }

    ExprPtr raw(const std::string& key, const Span& span) {
        return make_identifier(use("tesseraQuery_", key), span);
    }

    Kind kind_of(const std::string& key) const {
        const auto found = specs.find(key);
        return found == specs.end() ? Kind::Untyped : found->second.kind;
    }

    bool declared(const std::string& key, const Span& span) {
        if (typed && specs.find(key) == specs.end()) {
            sink.error(kForm, "the query key `" + key + "` is not declared", span,
                       "list it in the type argument or the default object of useSearchParams");
            failed = true;
            return false;
        }
        return true;
    }

    // The typed read of one key as an expression over the keyed observables.
    ExprPtr typed_read(const std::string& key, const Span& span) {
        const auto found = specs.find(key);
        const Kind kind = kind_of(key);
        ExprPtr value;
        switch (kind) {
        case Kind::Int:
            value = make_identifier(use("tesseraQueryInt_", key), span);
            break;
        case Kind::Bool:
            value = binary("||", binary("===", raw(key, span), make_string("true", span), span),
                           binary("===", raw(key, span), make_string("1", span), span), span);
            break;
        default:
            value = raw(key, span);
            break;
        }
        if (found != specs.end() && found->second.default_value) {
            value = conditional(binary("===", raw(key, span), make_string("", span), span),
                                internal::clone_expr(*found->second.default_value),
                                std::move(value), span);
        }
        return value;
    }

    bool read(Expr& expr, bool has) {
        if (expr.operands.size() != 2 || !expr.operands[1] ||
            expr.operands[1]->kind != ExprKind::String) {
            sink.error(kForm, "`searchParams.get` takes one literal key", expr.span,
                       "write searchParams.get(\"page\"); a computed key has no form");
            failed = true;
            return false;
        }
        const std::string key = expr.operands[1]->text;
        const Span span = expr.span;
        if (!declared(key, span)) {
            return false;
        }
        ExprPtr replacement = has ? binary("!==", raw(key, span), make_string("", span), span)
                                  : typed_read(key, span);
        expr = std::move(*replacement);
        return true;
    }

    // The string a value is written as: an int as its decimal text, a bool as "true" or removal.
    ExprPtr as_text(const std::string& key, ExprPtr value, const Span& span) {
        switch (kind_of(key)) {
        case Kind::Int: {
            std::vector<ExprPtr> holes;
            holes.push_back(std::move(value));
            auto text = make_operator(ExprKind::Template, std::string(), std::move(holes), span);
            text->template_strings = {"", ""};
            return text;
        }
        case Kind::Bool:
            return conditional(std::move(value), make_string("true", span), make_string("", span),
                               span);
        default:
            return value;
        }
    }

    bool write(Expr& expr) {
        const Expr* options = expr.operands.size() == 3 ? expr.operands[2].get() : nullptr;
        const bool options_ok =
            options == nullptr ||
            (options->kind == ExprKind::Object && options->properties.size() == 1 &&
             !options->spread_base && options->properties[0].key == "replace" &&
             options->properties[0].value &&
             options->properties[0].value->kind == ExprKind::Boolean);
        const bool object = (expr.operands.size() == 2 || expr.operands.size() == 3) &&
                            expr.operands[1] && expr.operands[1]->kind == ExprKind::Object &&
                            !expr.operands[1]->spread_base;
        const std::size_t count = object ? expr.operands[1]->properties.size() : 0;
        const bool values_ok =
            object && std::ranges::all_of(expr.operands[1]->properties, [](const auto& property) {
                return property.value != nullptr;
            });
        if (!object || !options_ok || !values_ok || count == 0 || count > kMaxSetKeys) {
            sink.error(
                kForm,
                "`setSearchParams` takes an object of one to four keys and, optionally, "
                "`{ replace: true }`",
                expr.span,
                "write setSearchParams({ page: next }); keys not named are kept and an empty "
                "string removes one. For more keys call it twice; the updater function and "
                "other options have no form");
            failed = true;
            return false;
        }
        const Span span = expr.span;
        std::vector<ExprPtr> args;
        for (ObjectProperty& property : expr.operands[1]->properties) {
            if (!declared(property.key, property.key_span)) {
                return false;
            }
            args.push_back(make_string(property.key, span));
            args.push_back(as_text(property.key, std::move(property.value), span));
        }
        const std::string method = count == 1 ? "set_query" : "set_query" + std::to_string(count);
        expr = std::move(*make_method_call(std::string(kService), method, std::move(args), span));
        return true;
    }

    bool operator()(Expr& expr) {
        if (expr.kind == ExprKind::Call && !expr.operands.empty() && expr.operands[0]) {
            Expr& callee = *expr.operands[0];
            if (callee.kind == ExprKind::Member && callee.operands.size() == 1 &&
                callee.operands[0] && callee.operands[0]->kind == ExprKind::Identifier &&
                callee.operands[0]->text == params &&
                (callee.text == "get" || callee.text == "has")) {
                read(expr, callee.text == "has");
                return false;
            }
            if (!setter.empty() && callee.kind == ExprKind::Identifier && callee.text == setter) {
                return write(expr);
            }
        }
        if (expr.kind == ExprKind::Identifier && (expr.text == params || expr.text == setter)) {
            sink.error(kForm, "the `useSearchParams` result is used in a form outside the shim",
                       expr.span,
                       "only searchParams.get(\"key\"), searchParams.has(\"key\") and "
                       "setSearchParams({ key: value }) have a form; getAll, toString and the "
                       "updater function do not");
            failed = true;
        }
        return true;
    }
};

// `{ page: int; q: string }` of the type argument and the literals of the default object.
bool read_specs(const Expr& call, std::map<std::string, KeySpec>& specs, DiagnosticSink& sink,
                const Span& span) {
    if (!call.type_args.empty()) {
        const TypeNode* type = call.type_args.size() == 1 ? call.type_args[0].get() : nullptr;
        if (type == nullptr || type->kind != TypeKind::Object) {
            sink.error(kForm, "the type argument of `useSearchParams` is an object type", span,
                       "write useSearchParams<{ page: int; q: string; open: bool }>()");
            return false;
        }
        for (const TypeMember& member : type->members) {
            const std::string name = member.type && member.type->kind == TypeKind::Name
                                         ? member.type->text
                                         : std::string();
            KeySpec spec;
            if (name == "int") {
                spec.kind = Kind::Int;
            } else if (name == "string") {
                spec.kind = Kind::String;
            } else if (name == "bool") {
                spec.kind = Kind::Bool;
            } else {
                sink.error(kForm, "the query key `" + member.name + "` has no typed read", span,
                           "a query value is `int`, `string` or `bool`");
                return false;
            }
            specs[member.name] = std::move(spec);
        }
    }
    if (call.operands.size() == 2 && call.operands[1]) {
        const Expr& init = *call.operands[1];
        if (init.kind != ExprKind::Object || init.spread_base) {
            sink.error(kForm, "the default of `useSearchParams` is an object literal", span,
                       "write useSearchParams({ page: 1, q: \"\" })");
            return false;
        }
        for (const ObjectProperty& property : init.properties) {
            const Expr* value = property.value.get();
            Kind kind = Kind::Untyped;
            if (value != nullptr && value->kind == ExprKind::String) {
                kind = Kind::String;
            } else if (value != nullptr && value->kind == ExprKind::Number &&
                       value->number == std::floor(value->number)) {
                kind = Kind::Int;
            } else if (value != nullptr && value->kind == ExprKind::Boolean) {
                kind = Kind::Bool;
            }
            const auto declared = specs.find(property.key);
            if (kind == Kind::Untyped ||
                (declared != specs.end() && declared->second.kind != kind)) {
                sink.error(kForm,
                           "the default of the query key `" + property.key +
                               "` is a string, integer or boolean literal of its declared type",
                           property.key_span, "write useSearchParams({ page: 1 })");
                return false;
            }
            KeySpec& spec = specs[property.key];
            spec.kind = kind;
            spec.default_value = internal::clone_expr(*value);
        }
    }
    return true;
}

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
                           call.operands.size() <= 2;
        if (!plain) {
            sink.error(kForm, "`useSearchParams` is not written in its accepted form", span,
                       "write `const [searchParams, setSearchParams] = useSearchParams();`, "
                       "optionally with a type argument or a default object");
            continue;
        }
        std::map<std::string, KeySpec> specs;
        if (!read_specs(call, specs, sink, span)) {
            continue;
        }
        const std::string params = statement.names[0];
        const std::string setter = statement.names.size() == 2 ? statement.names[1] : std::string();
        Uses uses{params, setter, sink, specs, !specs.empty(), {}, {}};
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
        for (const auto& [prefix, key] : uses.order) {
            replacement.push_back(make_keyed_observable_read(
                uses.names[prefix + key], std::string(kService),
                prefix == "tesseraQueryInt_" ? "query_int" : "query", key, span));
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
