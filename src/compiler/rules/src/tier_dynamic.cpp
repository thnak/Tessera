// SPDX-License-Identifier: MIT

// ADR-140 section 1: in the compiled tier a checked cast `as T` to a declared type is a dynamic
// feature and is refused with `TESSERA_TIER_DYNAMIC_CAST`, naming the feature and saying the
// interpreted tier owns it. The parser keeps the cast target on the expression (`Expr::cast_type`)
// because whether a name is a declared type is a module-level fact, known only after every item has
// been parsed. In the interpreted tier the cast is accepted and lowered to a runtime check.

#include "expr_walk.hpp"
#include "reporter.hpp"

#include <string>
#include <unordered_set>
#include <vector>

namespace tessera::compiler::rules {
namespace {

using jsx::Expr;
using jsx::Module;
using jsx::ModuleItem;
using jsx::TypeKind;
using jsx::TypeNode;

// True when `type` names a type the module declares (an alias, interface or enum, including one
// declared later in the file), a tuple, or `unknown`. Primitive assertions such as `as int` and
// anonymous structural assertions stay the common subset's no-op type assertion, which is what the
// compiled tier has always accepted.
bool is_checked_cast_target(const TypeNode& type, const std::unordered_set<std::string>& declared) {
    switch (type.kind) {
    case TypeKind::Tuple:
        return true;
    case TypeKind::Name:
        if (type.children.empty()) {
            return type.text == "unknown" || declared.contains(type.text);
        }
        return false;
    default:
        return false;
    }
}

void check_jsx(const jsx::JsxNode& node, const std::unordered_set<std::string>& declared,
               jsx::Tier mode, jsx::DiagnosticSink& sink, bool& found_cast);

void check_expr(const Expr& expr, const std::unordered_set<std::string>& declared, jsx::Tier mode,
                jsx::DiagnosticSink& sink, bool& found_cast) {
    if (expr.cast_type && is_checked_cast_target(*expr.cast_type, declared)) {
        if (mode == jsx::Tier::Compiled) {
            sink.report("TESSERA_TIER_DYNAMIC_CAST", jsx::Severity::Error,
                        "a checked cast (`as` to a declared type) is a dynamic feature and is "
                        "interpreted tier only",
                        expr.span, "compile the unit for the interpreted tier (ADR-140)",
                        std::nullopt);
        } else {
            found_cast = true;
        }
    }
    for (const jsx::ExprPtr& operand : expr.operands) {
        if (operand) {
            check_expr(*operand, declared, mode, sink, found_cast);
        }
    }
    for (const jsx::ObjectProperty& property : expr.properties) {
        if (property.value) {
            check_expr(*property.value, declared, mode, sink, found_cast);
        }
    }
    if (expr.spread_base) {
        check_expr(*expr.spread_base, declared, mode, sink, found_cast);
    }
    for (const jsx::ExprPtr& part : expr.spread_parts) {
        if (part) {
            check_expr(*part, declared, mode, sink, found_cast);
        }
    }
    for (const jsx::ExprPtr& key : expr.computed_keys) {
        if (key) {
            check_expr(*key, declared, mode, sink, found_cast);
        }
    }
    if (expr.jsx) {
        check_jsx(*expr.jsx, declared, mode, sink, found_cast);
    }
}

void check_jsx(const jsx::JsxNode& node, const std::unordered_set<std::string>& declared,
               jsx::Tier mode, jsx::DiagnosticSink& sink, bool& found_cast) {
    if (node.expr) {
        check_expr(*node.expr, declared, mode, sink, found_cast);
    }
    for (const jsx::JsxAttribute& attribute : node.attributes) {
        if (attribute.expr) {
            check_expr(*attribute.expr, declared, mode, sink, found_cast);
        }
    }
    for (const jsx::JsxPtr& child : node.children) {
        if (child) {
            check_jsx(*child, declared, mode, sink, found_cast);
        }
    }
}

void check_statement(const jsx::Statement& statement,
                     const std::unordered_set<std::string>& declared, jsx::Tier mode,
                     jsx::DiagnosticSink& sink, bool& found_cast) {
    if (statement.init) {
        check_expr(*statement.init, declared, mode, sink, found_cast);
    }
}

} // namespace

void check_tier_dynamic(const Module& module, jsx::DiagnosticSink& sink,
                        std::vector<std::string>& features) {
    const bool compiled = module.tier == jsx::Tier::Compiled;
    const jsx::Tier mode = compiled ? jsx::Tier::Compiled : jsx::Tier::Interpreted;
    bool found_cast = false;
    std::unordered_set<std::string> declared;
    for (const ModuleItem& item : module.items) {
        if (item.kind == jsx::ItemKind::TypeAlias && !item.name.empty()) {
            declared.insert(item.name);
        }
    }
    for (const ModuleItem& item : module.items) {
        if (!item.valid) {
            continue;
        }
        if (item.init) {
            check_expr(*item.init, declared, mode, sink, found_cast);
        }
        if (item.returned) {
            check_jsx(*item.returned, declared, mode, sink, found_cast);
        }
        for (const jsx::Statement& statement : item.body) {
            check_statement(statement, declared, mode, sink, found_cast);
        }
        if (item.guard_body) {
            check_expr(*item.guard_body, declared, mode, sink, found_cast);
        }
        if (item.hook_return) {
            check_expr(*item.hook_return, declared, mode, sink, found_cast);
        }
        for (const jsx::PropBinding& binding : item.props_bindings) {
            if (binding.default_value) {
                check_expr(*binding.default_value, declared, mode, sink, found_cast);
            }
        }
    }
    if (!compiled && found_cast) {
        features.push_back("cast");
    }
}

} // namespace tessera::compiler::rules
