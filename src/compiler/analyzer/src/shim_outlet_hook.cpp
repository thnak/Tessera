// SPDX-License-Identifier: MIT

// See shim_outlet_hook.hpp.

#include "shim_ast_build.hpp"
#include "shim_outlet_hook.hpp"

#include <algorithm>
#include <iterator>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";

void replace_in_jsx(JsxNode& node, const std::string& name);

// Every read of `name` becomes `children`. An arrow that rebinds the name shadows it, so its
// body is left alone.
void replace_in_expr(Expr& expr, const std::string& name) {
    if (expr.kind == ExprKind::Identifier && expr.text == name) {
        expr.text = "children";
        return;
    }
    if (expr.kind == ExprKind::Arrow && std::ranges::find(expr.params, name) != expr.params.end()) {
        return;
    }
    for (ExprPtr& operand : expr.operands) {
        if (operand) {
            replace_in_expr(*operand, name);
        }
    }
    for (ObjectProperty& property : expr.properties) {
        if (property.value) {
            replace_in_expr(*property.value, name);
        }
    }
    if (expr.spread_base) {
        replace_in_expr(*expr.spread_base, name);
    }
    for (ExprPtr& part : expr.spread_parts) {
        if (part) {
            replace_in_expr(*part, name);
        }
    }
    if (expr.jsx) {
        replace_in_jsx(*expr.jsx, name);
    }
}

void replace_in_jsx(JsxNode& node, const std::string& name) {
    for (JsxAttribute& attribute : node.attributes) {
        if (attribute.expr) {
            replace_in_expr(*attribute.expr, name);
        }
    }
    for (JsxPtr& child : node.children) {
        if (child) {
            replace_in_jsx(*child, name);
        }
    }
    if (node.expr) {
        replace_in_expr(*node.expr, name);
    }
}

} // namespace

void rewrite_outlet_hook(Module& module, DiagnosticSink& sink, const std::string& use_local) {
    if (use_local.empty()) {
        return;
    }
    const auto is_read = [&](const Statement& statement) {
        return statement.init && statement.init->kind == ExprKind::Call &&
               !statement.init->operands.empty() && statement.init->operands[0] &&
               statement.init->operands[0]->kind == ExprKind::Identifier &&
               statement.init->operands[0]->text == use_local;
    };
    for (ModuleItem& item : module.items) {
        const bool hook = item.kind == ItemKind::Hook;
        if (item.kind != ItemKind::Component && !hook) {
            continue;
        }
        const bool has_children =
            item.props_destructured &&
            std::ranges::any_of(item.props_bindings, [](const PropBinding& binding) {
                return binding.name == "children";
            });
        std::vector<std::string> names;
        for (Statement& statement : item.body) {
            if (!is_read(statement)) {
                continue;
            }
            const Expr& call = *statement.init;
            const bool plain = statement.kind == StatementKind::Const && !statement.array_pattern &&
                               statement.object_pattern.empty() && statement.names.size() == 1 &&
                               call.operands.size() == 1 && call.type_args.empty();
            if (hook) {
                sink.error(kForm, "`useOutlet` is not accepted inside a custom hook",
                           statement.span,
                           "read it in the layout component and pass the value to the hook");
            } else if (!plain) {
                sink.error(kForm, "`useOutlet` is not written in its accepted form", statement.span,
                           "write `const outlet = useOutlet();`");
            } else if (!has_children) {
                sink.error(kForm,
                           "`useOutlet` needs the layout component to declare `children: Children`",
                           statement.span,
                           "write function Layout({ children }: { children: Children }) and "
                           "keep the hook in its body");
            } else {
                names.push_back(statement.names.front());
                statement.init.reset(); // erased below
            }
        }
        if (names.empty()) {
            continue;
        }
        std::erase_if(item.body, [](const Statement& statement) {
            return statement.kind == StatementKind::Const && !statement.init &&
                   statement.names.size() == 1;
        });
        for (const std::string& name : names) {
            for (Statement& statement : item.body) {
                if (statement.init) {
                    replace_in_expr(*statement.init, name);
                }
            }
            if (item.returned) {
                replace_in_jsx(*item.returned, name);
            }
        }
    }
}

} // namespace tessera::compiler::jsx::shim
