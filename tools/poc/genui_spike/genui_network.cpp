// SPDX-License-Identifier: MIT

#include "genui_network.hpp"

#include <functional>
#include <set>
#include <string_view>

namespace tessera::genui_spike {
namespace {

namespace jsx = tessera::compiler::jsx;

bool is_network_call(const jsx::Expr& expr) {
    return expr.kind == jsx::ExprKind::Call && !expr.operands.empty() &&
           expr.operands[0]->kind == jsx::ExprKind::Identifier && expr.operands[0]->text == "fetch";
}

bool is_chain_method(std::string_view name) {
    return name == "then" || name == "catch" || name == "finally";
}

// `x.then(...)`, `x.catch(...)`, `x.finally(...)`: the receiver, or null.
const jsx::Expr* chain_receiver(const jsx::Expr& expr) {
    if (expr.kind != jsx::ExprKind::Call || expr.operands.empty()) {
        return nullptr;
    }
    const jsx::Expr& callee = *expr.operands[0];
    if (callee.kind != jsx::ExprKind::Member || !is_chain_method(callee.text) ||
        callee.operands.empty()) {
        return nullptr;
    }
    return callee.operands[0].get();
}

bool is_await(const jsx::Expr& expr) {
    return expr.kind == jsx::ExprKind::Unary && expr.text == "await" && !expr.operands.empty();
}

using ExprFn = std::function<void(const jsx::Expr&)>;

void each_in_jsx(const jsx::JsxNode& node, const ExprFn& fn) {
    for (const jsx::JsxAttribute& attribute : node.attributes) {
        if (attribute.expr) {
            fn(*attribute.expr);
        }
    }
    if (node.expr) {
        fn(*node.expr);
    }
    for (const jsx::JsxPtr& child : node.children) {
        if (child) {
            each_in_jsx(*child, fn);
        }
    }
}

void each_child(const jsx::Expr& expr, const ExprFn& fn) {
    for (const jsx::ExprPtr& operand : expr.operands) {
        if (operand) {
            fn(*operand);
        }
    }
    for (const jsx::ObjectProperty& property : expr.properties) {
        if (property.value) {
            fn(*property.value);
        }
    }
    if (expr.spread_base) {
        fn(*expr.spread_base);
    }
    if (expr.jsx) {
        each_in_jsx(*expr.jsx, fn);
    }
}

class Scan {
public:
    explicit Scan(const jsx::Module& module)
        : module_(module) {}

    std::optional<std::string> run() {
        for (const jsx::ModuleItem& item : module_.items) {
            collect_item(item);
        }
        for (const jsx::ModuleItem& item : module_.items) {
            check_item(item);
        }
        return found_;
    }

private:
    void collect(const jsx::Expr& expr) {
        if (const jsx::Expr* receiver = chain_receiver(expr);
            receiver != nullptr && receiver->kind == jsx::ExprKind::Identifier) {
            consumed_names_.insert(receiver->text);
        }
        if (is_await(expr) && expr.operands[0]->kind == jsx::ExprKind::Identifier) {
            consumed_names_.insert(expr.operands[0]->text);
        }
        each_child(expr, [&](const jsx::Expr& child) { collect(child); });
    }

    void collect_item(const jsx::ModuleItem& item) {
        if (item.init) {
            collect(*item.init);
        }
        for (const jsx::Statement& statement : item.body) {
            if (statement.init) {
                collect(*statement.init);
            }
        }
        if (item.returned) {
            each_in_jsx(*item.returned, [&](const jsx::Expr& child) { collect(child); });
        }
        if (item.hook_return) {
            collect(*item.hook_return);
        }
    }

    void report(const jsx::Expr& call, std::string_view bound) {
        if (found_) {
            return;
        }
        std::string text = "TESSERA_JSX_SUBSET_CALL: a `fetch(...)` result that is never consumed";
        if (!bound.empty()) {
            text += " (bound to `" + std::string(bound) + "`, which nothing chains or awaits)";
        }
        text +=
            " at offset " + std::to_string(call.span.offset) +
            ": a network request must be explicit, so chain `.then`/`.catch` on it or `await` it "
            "in a `useAsyncEffect`";
        found_ = std::move(text);
    }

    void check(const jsx::Expr& expr, bool consumed, std::string_view bound = {}) {
        if (found_) {
            return;
        }
        if (is_network_call(expr) && !consumed) {
            report(expr, bound);
            return;
        }
        if (const jsx::Expr* receiver = chain_receiver(expr)) {
            check(*receiver, true);
            for (std::size_t i = 1; i < expr.operands.size(); ++i) {
                check(*expr.operands[i], false);
            }
            return;
        }
        if (is_await(expr)) {
            check(*expr.operands[0], true);
            return;
        }
        if (expr.kind == jsx::ExprKind::Const && expr.operands.size() == 1) {
            check(*expr.operands[0], consumed_names_.contains(expr.text), expr.text);
            return;
        }
        each_child(expr, [&](const jsx::Expr& child) { check(child, false); });
    }

    void check_item(const jsx::ModuleItem& item) {
        if (item.init) {
            check(*item.init, false);
        }
        for (const jsx::Statement& statement : item.body) {
            if (!statement.init) {
                continue;
            }
            const bool single_const = statement.kind == jsx::StatementKind::Const &&
                                      !statement.array_pattern && statement.names.size() == 1;
            const bool read = single_const && consumed_names_.contains(statement.names[0]);
            check(*statement.init, read, single_const ? statement.names[0] : std::string_view{});
        }
        if (item.returned) {
            each_in_jsx(*item.returned, [&](const jsx::Expr& child) { check(child, false); });
        }
        if (item.hook_return) {
            check(*item.hook_return, false);
        }
    }

    const jsx::Module& module_;
    std::set<std::string, std::less<>> consumed_names_;
    std::optional<std::string> found_;
};

} // namespace

std::optional<std::string> unconsumed_network_call(const jsx::Module& module) {
    return Scan(module).run();
}

} // namespace tessera::genui_spike
