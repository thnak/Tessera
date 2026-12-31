// SPDX-License-Identifier: MIT

#include "form_initial.hpp"
#include "shim_ast_build.hpp"
#include "shim_walk.hpp"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr const char* kCode = "TESSERA_SHIM_FORM";

// The library `Form` of this module: `<Form>` from `tessera-ui`, or the `<form>` tag, which lowers
// onto it. A project's own `Form` component keeps its object prop.
bool imports_library_form(const Module& module) {
    return std::ranges::any_of(module.items, [](const ModuleItem& item) {
        return item.kind == ItemKind::Import &&
               (item.source == "tessera-ui" || item.source == "tessera-ui/Form") &&
               std::ranges::any_of(item.names, [](const ImportName& name) {
                   return name.name == "Form" && name.local() == "Form";
               });
    });
}

std::optional<std::string> literal_text(const Expr& value) {
    switch (value.kind) {
    case ExprKind::String:
    case ExprKind::Number:
        return value.text;
    case ExprKind::Boolean:
        return std::string(value.boolean ? "true" : "false");
    case ExprKind::Unary:
        if (value.text == "-" && value.operands.size() == 1 && value.operands[0] &&
            value.operands[0]->kind == ExprKind::Number) {
            return "-" + value.operands[0]->text;
        }
        return std::nullopt;
    default:
        return std::nullopt;
    }
}

class InitialRewriter {
public:
    InitialRewriter(bool library_form, DiagnosticSink& sink)
        : library_form_(library_form),
          sink_(sink) {}

    bool operator()(JsxNode& node) {
        if (node.kind != JsxKind::Element ||
            !(node.tag == "form" || (node.tag == "Form" && library_form_))) {
            return true;
        }
        for (JsxAttribute& attribute : node.attributes) {
            if (attribute.name == "initial" && attribute.expr &&
                attribute.expr->kind == ExprKind::Object) {
                rewrite(attribute.expr);
            }
        }
        return true;
    }

    bool operator()(Expr&) {
        return true;
    }

private:
    void rewrite(ExprPtr& object) {
        const Span span = object->span;
        if (object->spread_base || !object->computed_keys.empty()) {
            sink_.error(kCode, "`initial` of a `Form` takes literal keys and no spread", span,
                        "write each field as `name: value`");
            return;
        }
        auto list = std::make_unique<Expr>();
        list->kind = ExprKind::Array;
        list->span = span;
        list->height = 2;
        for (const ObjectProperty& property : object->properties) {
            const std::optional<std::string> value =
                property.value ? literal_text(*property.value) : std::nullopt;
            if (property.value && property.value->kind == ExprKind::Array) {
                sink_.error(kCode,
                            "an array in `initial` seeds a field array, which is not built yet",
                            property.key_span, "seed one `Field` per value");
                return;
            }
            if (!value) {
                sink_.error(
                    kCode, "a value of `initial` must be a string, number or boolean literal",
                    property.key_span, "set a computed value with `formValue` on the `Field`");
                return;
            }
            if (property.key.empty() || property.key.find('=') != std::string::npos) {
                sink_.error(kCode, "a field name in `initial` must be non-empty and hold no `=`",
                            property.key_span, "rename the field");
                return;
            }
            list->operands.push_back(make_string(property.key + "=" + *value, property.key_span));
        }
        object = std::move(list);
    }

    bool library_form_;
    DiagnosticSink& sink_;
};

} // namespace

void rewrite_form_initial(Module& module, DiagnosticSink& sink) {
    InitialRewriter rewriter(imports_library_form(module), sink);
    for (ModuleItem& item : module.items) {
        if (item.kind == ItemKind::Component) {
            walk_item(item, rewriter);
        }
    }
}

} // namespace tessera::compiler::jsx::shim
