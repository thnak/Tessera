// SPDX-License-Identifier: MIT

// What a mock may not do, found before it runs, with the place it was written
// (docs/specs/studio-mock-services-v1.md sections 3.4 and 9).

#include "mock/module.hpp"

#include <algorithm>
#include <array>
#include <set>

namespace tessera::dev::mock {
namespace {

using jsx::Expr;
using jsx::ExprKind;

constexpr std::size_t kMaxFindings = 16;

// The ambient authority a mock does not get: DOM, network, wall clock, worker plumbing.
constexpr std::array<std::string_view, 30> kForbidden = {"window",
                                                         "document",
                                                         "self",
                                                         "globalThis",
                                                         "navigator",
                                                         "location",
                                                         "fetch",
                                                         "XMLHttpRequest",
                                                         "WebSocket",
                                                         "EventSource",
                                                         "importScripts",
                                                         "postMessage",
                                                         "Worker",
                                                         "indexedDB",
                                                         "localStorage",
                                                         "sessionStorage",
                                                         "caches",
                                                         "process",
                                                         "Date",
                                                         "performance",
                                                         "setTimeout",
                                                         "setInterval",
                                                         "setImmediate",
                                                         "queueMicrotask",
                                                         "requestAnimationFrame",
                                                         "Atomics",
                                                         "SharedArrayBuffer",
                                                         "WebAssembly",
                                                         "crypto",
                                                         "console"};

constexpr std::array<std::string_view, 29> kStatics = {"Math.PI",
                                                       "Math.min",
                                                       "Math.max",
                                                       "Math.floor",
                                                       "Math.ceil",
                                                       "Math.round",
                                                       "Math.trunc",
                                                       "Math.abs",
                                                       "Math.sqrt",
                                                       "Math.pow",
                                                       "Math.sign",
                                                       "Math.random",
                                                       "Number.parseInt",
                                                       "Number.parseFloat",
                                                       "Number.isInteger",
                                                       "Number.isFinite",
                                                       "Array.isArray",
                                                       "Array.from",
                                                       "Object.keys",
                                                       "Object.values",
                                                       "Object.entries",
                                                       "Object.assign",
                                                       "Object.fromEntries",
                                                       "JSON.stringify",
                                                       "JSON.parse",
                                                       "Math",
                                                       "JSON",
                                                       "Object",
                                                       "Array"};

struct Checker {
    std::vector<std::set<std::string, std::less<>>> scopes;
    std::vector<Failure> found;

    void report(std::string code, const Expr& at, std::string message) {
        if (found.size() < kMaxFindings) {
            found.push_back({std::move(code), std::move(message), at.span.offset});
        }
    }

    [[nodiscard]] bool declared(std::string_view name) const {
        return std::ranges::any_of(scopes,
                                   [name](const auto& scope) { return scope.contains(name); });
    }

    void name(const Expr& at) {
        if (declared(at.text) || is_mock_global(at.text)) {
            return;
        }
        if (at.text == "eval" || at.text == "Function" || at.text == "require") {
            report("TESSERA_MOCK_DYNAMIC_CODE", at, "`" + at.text + "` runs code a mock may not");
        } else if (std::ranges::find(kForbidden, at.text) != kForbidden.end()) {
            report("TESSERA_MOCK_SANDBOX_VIOLATION", at,
                   "`" + at.text + "` is not available to a mock; use `ctx`");
        } else {
            report("TESSERA_MOCK_SYNTAX", at, "`" + at.text + "` is not defined");
        }
    }

    // The names a statement list declares, which its functions may use before their line.
    void declare(const std::vector<jsx::ExprPtr>& statements) {
        for (const jsx::ExprPtr& item : statements) {
            if (item->kind == ExprKind::Const) {
                scopes.back().insert(item->text);
            }
        }
    }

    void block(const std::vector<jsx::ExprPtr>& statements) {
        scopes.emplace_back();
        declare(statements);
        for (const jsx::ExprPtr& item : statements) {
            visit(*item);
        }
        scopes.pop_back();
    }

    void arrow(const Expr& expr) {
        if (expr.is_async) {
            report("TESSERA_MOCK_ASYNC_UNSUPPORTED", expr, "a handler is synchronous");
        }
        scopes.emplace_back();
        for (const std::string& param : expr.params) {
            scopes.back().insert(param);
        }
        for (const jsx::ParamPatternBinding& binding : expr.param_bindings) {
            scopes.back().insert(binding.local);
        }
        if (!expr.text.empty()) {
            scopes.back().insert(expr.text);
        }
        if (expr.arrow_block_body) {
            declare(expr.operands);
        }
        for (const jsx::ExprPtr& item : expr.operands) {
            visit(*item);
        }
        scopes.pop_back();
    }

    void children(const Expr& expr) {
        for (const jsx::ExprPtr& operand : expr.operands) {
            visit(*operand);
        }
        for (const jsx::ObjectProperty& property : expr.properties) {
            visit(*property.value);
        }
        if (expr.spread_base) {
            visit(*expr.spread_base);
        }
        for (const jsx::ExprPtr& part : expr.spread_parts) {
            visit(*part);
        }
        for (const jsx::ExprPtr& key : expr.computed_keys) {
            if (key) {
                visit(*key);
            }
        }
    }

    void visit(const Expr& expr) {
        switch (expr.kind) {
        case ExprKind::Identifier:
            name(expr);
            return;
        case ExprKind::Arrow:
            arrow(expr);
            return;
        case ExprKind::Block:
            block(expr.operands);
            return;
        case ExprKind::ForOf:
            visit(*expr.operands[0]);
            scopes.emplace_back();
            scopes.back().insert(expr.text);
            visit(*expr.operands[1]);
            scopes.pop_back();
            return;
        case ExprKind::Loop:
            scopes.emplace_back();
            declare(expr.operands[0]->operands);
            for (const jsx::ExprPtr& init : expr.operands[0]->operands) {
                visit(*init);
            }
            visit(*expr.operands[1]);
            for (const jsx::ExprPtr& update : expr.operands[2]->operands) {
                visit(*update);
            }
            visit(*expr.operands[3]);
            scopes.pop_back();
            return;
        case ExprKind::Try:
            visit(*expr.operands[0]);
            scopes.emplace_back();
            scopes.back().insert(expr.text);
            visit(*expr.operands[1]);
            scopes.pop_back();
            visit(*expr.operands[2]);
            return;
        case ExprKind::Member:
            if (expr.text != "[]" && expr.operands[0]->kind == ExprKind::Identifier &&
                !declared(expr.operands[0]->text)) {
                const std::string& space = expr.operands[0]->text;
                const std::string full = space + "." + expr.text;
                if ((space == "Math" || space == "JSON" || space == "Object" || space == "Array" ||
                     space == "Number") &&
                    std::ranges::find(kStatics, full) == kStatics.end()) {
                    report("TESSERA_MOCK_SYNTAX", expr,
                           "`" + full + "` is not available to a mock");
                }
            }
            children(expr);
            return;
        case ExprKind::Unary:
            if (expr.text == "await") {
                report("TESSERA_MOCK_ASYNC_UNSUPPORTED", expr, "a handler is synchronous");
            }
            children(expr);
            return;
        case ExprKind::AsyncFunction:
            report("TESSERA_MOCK_ASYNC_UNSUPPORTED", expr, "a handler is synchronous");
            return;
        case ExprKind::Jsx:
            report("TESSERA_MOCK_SYNTAX", expr, "a mock has no JSX");
            return;
        case ExprKind::Regex:
            report("TESSERA_MOCK_SYNTAX", expr, "a mock has no regular expressions");
            return;
        case ExprKind::Call:
            if (expr.boolean) {
                report("TESSERA_MOCK_SYNTAX", expr,
                       "`new` is not supported; use an array or an object");
            }
            children(expr);
            return;
        default:
            children(expr);
            return;
        }
    }
};

} // namespace

std::vector<Failure> check_script(const jsx::ScriptModule& module) {
    Checker checker;
    checker.scopes.emplace_back();
    checker.declare(module.statements);
    for (const jsx::ExprPtr& item : module.statements) {
        checker.visit(*item);
    }
    if (module.exported) {
        checker.visit(*module.exported);
    }
    return std::move(checker.found);
}

} // namespace tessera::dev::mock
