// SPDX-License-Identifier: MIT

#include "hook_expansion_internal.hpp"
#include "shim_ast_build.hpp"
#include "shim_i18n_key.hpp"
#include "shim_i18n_message.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";
constexpr std::string_view kMessageCall = "tesseraMessage";

class TCall {
public:
    explicit TCall(const TContext& context)
        : module_(context.module),
          item_(&context.component),
          sink_(context.sink),
          catalog_(context.catalog),
          used_(context.used),
          default_ns_(context.default_ns),
          defaulted_(context.defaulted) {}

    // `t("key")`, `t("key", { name, count })`, `t("key", "Default")`, `t("key", "Default",
    // values)`, `t("key", values, "Default")` and the options `ns` and `defaultValue` among the
    // values. The key is a literal, `ns:key`, or a prop typed as a union of literals (one branch
    // each). Anything else i18next accepts (`context`, `returnObjects`, `lng`, ...) has no form.
    [[nodiscard]] bool rewrite(Expr& call, bool in_arrow) {
        const std::size_t argc = call.operands.size() - 1;
        if (argc == 0 || argc > 3) {
            sink_.error(kForm, "`t` takes a key, optional values and an optional default value",
                        call.span, "write `t(\"key\")` or `t(\"key\", { name })`");
            return false;
        }
        Call parts;
        parts.span = call.span;
        if (!read_options(call, argc, parts)) {
            return false;
        }
        const Expr& key = *call.operands[1];
        std::vector<std::string> keys;
        std::vector<std::string> selectors;
        const Expr* subject = nullptr;
        bool typed = false;
        if (key.kind == ExprKind::String) {
            keys.push_back(key.text);
        } else if (auto choice = key_choice(module_, *item_, key)) {
            if (choice->keys.size() > kMaxKeyUnion) {
                sink_.error(kForm,
                            "the key type has " + std::to_string(choice->keys.size()) +
                                " alternatives; at most " + std::to_string(kMaxKeyUnion) +
                                " expand into a message",
                            key.span, "split the union by feature or section");
                return false;
            }
            keys = std::move(choice->keys);
            selectors = std::move(choice->selectors);
            subject = choice->subject;
            typed = choice->typed;
        } else {
            sink_.error(kForm,
                        "the key of `t` is a string literal, a `const` string, a template over a "
                        "prop typed as a union of string literals, or such a prop, not an "
                        "expression",
                        key.span,
                        "a key that cannot be read at build time cannot be extracted or checked; "
                        "declare the prop as `\"a\" | \"b\"`");
            return false;
        }
        std::vector<ExprPtr> branches;
        for (const std::string& written : keys) {
            ExprPtr branch = message_for(written, parts, call.height, in_arrow);
            if (!branch) {
                return false;
            }
            branches.push_back(std::move(branch));
        }
        ExprPtr result = std::move(branches.back());
        for (std::size_t i = branches.size() - 1; typed && i-- > 0;) {
            std::vector<ExprPtr> test;
            test.push_back(internal::clone_expr(*subject));
            test.push_back(make_string(selectors[i], key.span));
            std::vector<ExprPtr> parts_of;
            parts_of.push_back(make_operator(ExprKind::Binary, "===", std::move(test), key.span));
            parts_of.push_back(std::move(branches[i]));
            parts_of.push_back(std::move(result));
            result = make_operator(ExprKind::Conditional, "?:", std::move(parts_of), call.span);
        }
        call = std::move(*result);
        return true;
    }

    // What a `t` call carries besides its key.
    struct Call {
        Span span;
        ExprPtr values;       // the interpolation object, null when none
        std::string ns;       // the `ns` option
        std::string context;  // the `context` option: the id is `key_<context>`
        bool ordinal = false; // `ordinal: true`: the id is `key_ordinal` (a selectordinal message)
        std::optional<std::string> default_value;
    };

    [[nodiscard]] bool read_options(Expr& call, std::size_t argc, Call& parts) {
        for (std::size_t i = 2; i <= argc; ++i) {
            Expr& argument = *call.operands[i];
            if (argument.kind == ExprKind::String) {
                if (parts.default_value) {
                    sink_.error(kForm, "`t` has one default value", argument.span,
                                "drop the second string or the `defaultValue` option");
                    return false;
                }
                parts.default_value = argument.text;
            } else if (argument.kind == ExprKind::Object && !parts.values) {
                parts.values = internal::clone_expr(argument);
            } else {
                sink_.error(
                    kForm,
                    "the values of `t` are an object literal and its default value a string "
                    "literal",
                    argument.span,
                    "write `t(\"key\", { name, count })` or `t(\"key\", \"Default\")`");
                return false;
            }
        }
        if (parts.values && !split_options(*parts.values, parts)) {
            return false;
        }
        return !parts.values || values_ok(*parts.values);
    }

    // Moves the `ns` and `defaultValue` options out of the values object; an object that held
    // only options is dropped.
    [[nodiscard]] bool split_options(Expr& values, Call& parts) {
        if (values.spread_base) {
            return true; // values_ok reports it
        }
        bool moved = false;
        std::vector<ObjectProperty> kept;
        for (ObjectProperty& property : values.properties) {
            const bool is_ns = property.key == "ns";
            const bool is_default = property.key == "defaultValue";
            if (property.key == "context" || property.key == "ordinal") {
                const bool is_context = property.key == "context";
                const bool good =
                    property.value && (is_context ? property.value->kind == ExprKind::String &&
                                                        !property.value->text.empty()
                                                  : property.value->kind == ExprKind::Boolean);
                if (!good) {
                    sink_.error(kForm,
                                is_context ? "the `context` option of `t` is a string literal"
                                           : "the `ordinal` option of `t` is a boolean literal",
                                property.key_span,
                                is_context ? "write `{ context: \"male\" }`"
                                           : "write `{ ordinal: true, count }`");
                    return false;
                }
                if (is_context) {
                    parts.context = property.value->text;
                } else {
                    parts.ordinal = property.value->boolean;
                }
                moved = true;
                continue;
            }
            if (!is_ns && !is_default) {
                if (is_unsupported_option(property.key)) {
                    sink_.error(
                        kForm, "the `" + property.key + "` option of `t` has no form",
                        property.key_span,
                        "i18next options other than `ns`, `defaultValue` and `count` are not "
                        "emulated (ADR-106)");
                    return false;
                }
                kept.push_back(std::move(property));
                continue;
            }
            if (!property.value || property.value->kind != ExprKind::String ||
                (is_default && parts.default_value)) {
                sink_.error(kForm, "the `" + property.key + "` option of `t` is one string literal",
                            property.key_span,
                            "write `{ ns: \"common\", defaultValue: \"Save\" }`");
                return false;
            }
            if (is_ns) {
                parts.ns = property.value->text;
            } else {
                parts.default_value = property.value->text;
            }
            moved = true;
        }
        values.properties = std::move(kept);
        if (moved && values.properties.empty()) {
            parts.values.reset();
        }
        return true;
    }

    [[nodiscard]] static bool is_unsupported_option(std::string_view key) {
        for (const std::string_view option :
             {"returnObjects", "lng", "lngs", "fallbackLng", "replace", "interpolation",
              "postProcess", "joinArrays", "keySeparator", "nsSeparator"}) {
            if (key == option) {
                return true;
            }
        }
        return false;
    }

    // The message of one literal key: the IR `message` read, or, when the catalog is known and
    // lacks the key but the call has a default value, that default as a literal text.
    [[nodiscard]] ExprPtr message_for(const std::string& written, const Call& parts,
                                      std::uint32_t height, bool in_arrow) {
        std::string error;
        const auto id = catalog_id(written, default_ns_, parts.ns, error);
        if (!id) {
            sink_.error(kForm, error, parts.span, "catalog keys are `key` or `ns:key` ids");
            return nullptr;
        }
        std::string full = *id;
        if (!parts.context.empty()) {
            full += "_" + parts.context;
            // i18next falls back to the key without its context; so does the build.
            if (catalog_ != nullptr && catalog_->count(full) == 0 && catalog_->count(*id) != 0) {
                full = *id;
            }
        }
        if (parts.ordinal) {
            full += "_ordinal";
        }
        if (catalog_ != nullptr && catalog_->count(full) == 0) {
            if (!parts.default_value) {
                sink_.error(kForm,
                            "the key `" + full + "` of `t` is not in the default-locale catalog",
                            parts.span,
                            catalog_->empty() ? "the catalog has no keys"
                                              : "nearest keys: " + nearest_keys(*catalog_, full));
                return nullptr;
            }
            if (defaulted_ != nullptr) {
                defaulted_->emplace(full, *parts.default_value);
            }
            ExprPtr text =
                default_text(*parts.default_value, parts.values.get(), parts.span, error);
            if (!text) {
                sink_.error(kForm, error, parts.span,
                            "carry the value: `t(\"k\", \"Hi {{name}}\", { name })`");
            }
            return text;
        }
        if (used_ != nullptr) {
            used_->insert(full);
        }
        auto message = make_call(std::string(kMessageCall), parts.span);
        message->height = height;
        message->operands.push_back(make_string(full, parts.span));
        // A render read depends on the locale epoch (its identifier is the proof). Inside a
        // handler or an effect there is nothing to re-render: the read is one service-side format
        // of the locale at that moment, with no epoch operand (#1106).
        if (!in_arrow) {
            message->operands.push_back(make_identifier(std::string(kI18nEpochName), parts.span));
        }
        if (parts.values) {
            message->operands.push_back(internal::clone_expr(*parts.values));
        }
        return message;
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

private:
    const Module& module_;
    const ModuleItem* item_;
    DiagnosticSink& sink_;
    const std::set<std::string>* catalog_;
    std::set<std::string>* used_;
    const std::string& default_ns_;
    std::map<std::string, std::string>* defaulted_;
};

} // namespace

bool lower_t_call(const TContext& context, Expr& call, bool in_arrow) {
    return TCall(context).rewrite(call, in_arrow);
}

} // namespace tessera::compiler::jsx::shim