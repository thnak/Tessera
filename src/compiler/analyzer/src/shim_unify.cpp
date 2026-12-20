// SPDX-License-Identifier: MIT

#include "shim_unify.hpp"

#include <algorithm>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

using Renames = std::map<std::string, std::string>;

bool is_router_binding(const Statement& statement) {
    if (statement.kind != StatementKind::Const || statement.names.size() != 1 || !statement.init) {
        return false;
    }
    const Expr& call = *statement.init;
    return call.kind == ExprKind::Call && call.operands.size() == 1 && call.operands[0] &&
           call.operands[0]->kind == ExprKind::Identifier &&
           call.operands[0]->text == "useService" && call.type_args.size() == 1 &&
           call.type_args[0] && call.type_args[0]->kind == TypeKind::Name &&
           call.type_args[0]->text == "RouterService";
}

void rename(JsxNode& node, const Renames& renames);

void rename(Expr& expr, const Renames& renames) {
    if (expr.kind == ExprKind::Identifier) {
        if (const auto found = renames.find(expr.text); found != renames.end()) {
            expr.text = found->second;
        }
    }
    for (ExprPtr& operand : expr.operands) {
        if (operand) {
            rename(*operand, renames);
        }
    }
    for (ObjectProperty& property : expr.properties) {
        if (property.value) {
            rename(*property.value, renames);
        }
    }
    if (expr.spread_base) {
        rename(*expr.spread_base, renames);
    }
    for (ExprPtr& part : expr.spread_parts) {
        if (part) {
            rename(*part, renames);
        }
    }
    if (expr.jsx) {
        rename(*expr.jsx, renames);
    }
}

void rename(JsxNode& node, const Renames& renames) {
    for (JsxAttribute& attribute : node.attributes) {
        if (attribute.expr) {
            rename(*attribute.expr, renames);
        }
    }
    for (JsxPtr& child : node.children) {
        if (child) {
            rename(*child, renames);
        }
    }
    if (node.expr) {
        rename(*node.expr, renames);
    }
}

void unify(ModuleItem& item) {
    Renames renames;
    std::string canonical;
    std::vector<Statement> kept;
    kept.reserve(item.body.size());
    for (Statement& statement : item.body) {
        if (!is_router_binding(statement)) {
            kept.push_back(std::move(statement));
            continue;
        }
        if (canonical.empty()) {
            canonical = statement.names.front();
            kept.push_back(std::move(statement));
        } else {
            renames[statement.names.front()] = canonical;
        }
    }
    if (renames.empty()) {
        item.body = std::move(kept);
        return;
    }
    for (Statement& statement : kept) {
        if (statement.init) {
            rename(*statement.init, renames);
        }
    }
    if (item.returned) {
        rename(*item.returned, renames);
    }
    item.body = std::move(kept);
}

} // namespace

void unify_router_bindings(Module& module) {
    for (ModuleItem& item : module.items) {
        if (item.kind == ItemKind::Component) {
            unify(item);
        }
    }
}

} // namespace tessera::compiler::jsx::shim
