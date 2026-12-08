// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
#include "shim_timers.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";

bool is_timer_hook(std::string_view name) {
    return name == "useTimeout" || name == "useInterval" || name == "useDebouncedValue";
}

std::string_view callee_of(const Expr& expr) {
    if (expr.kind == ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
        expr.operands[0]->kind == ExprKind::Identifier) {
        return expr.operands[0]->text;
    }
    return {};
}

bool is_name(const ExprPtr& expr) {
    return expr && expr->kind == ExprKind::Identifier;
}

bool is_delay(const ExprPtr& expr) {
    return is_name(expr) || (expr && expr->kind == ExprKind::Number);
}

void add_dep(std::vector<std::string>& deps, const ExprPtr& expr) {
    if (is_name(expr) && std::ranges::find(deps, expr->text) == deps.end()) {
        deps.push_back(expr->text);
    }
}

// `useEffect(() => { <timer>(<callback>, <ms>); }, [deps])`; the callback and delay are the
// author's own nodes, so a diagnostic inside them still points at the source.
Statement make_timer_effect(const char* timer, ExprPtr callback, ExprPtr delay,
                            const std::vector<std::string>& deps, const Span& span) {
    auto call = make_call(timer, span);
    call->height = std::max({call->height, callback->height + 1, delay->height + 1});
    call->operands.push_back(std::move(callback));
    call->operands.push_back(std::move(delay));
    Statement effect = make_effect(std::move(call), nullptr, deps, span);
    return effect;
}

bool fail(DiagnosticSink& sink, const Statement& statement, std::string_view hook,
          std::string_view form) {
    sink.error(kForm, "`" + std::string(hook) + "` is not written in its accepted form",
               statement.span, "write `" + std::string(form) + "`");
    return false;
}

// Returns the statements replacing `statement`, or empty (after reporting) to keep it.
std::vector<Statement> expand(Statement& statement, DiagnosticSink& sink) {
    Expr& call = *statement.init;
    const std::string hook(callee_of(call));
    const Span span = statement.span;
    std::vector<Statement> out;
    if (hook == "useDebouncedValue") {
        const bool plain = statement.kind == StatementKind::Const && !statement.array_pattern &&
                           statement.object_pattern.empty() && statement.names.size() == 1 &&
                           call.operands.size() == 3 && call.type_args.size() == 1 &&
                           is_name(call.operands[1]) && is_delay(call.operands[2]);
        if (!plain) {
            fail(sink, statement, hook, "const d = useDebouncedValue<string>(query, 300);");
            return out;
        }
        const std::string name = statement.names.front();
        const std::string setter = "tesseraDebounce_" + name;
        std::vector<std::string> deps;
        add_dep(deps, call.operands[1]);
        add_dep(deps, call.operands[2]);

        auto initial = make_call("useState", span);
        initial->type_args = std::move(call.type_args);
        initial->operands.push_back(make_identifier(call.operands[1]->text, span));
        initial->height = 3;
        Statement cell = make_const(name, std::move(initial), span);
        cell.names.push_back(setter);
        cell.array_pattern = true;
        out.push_back(std::move(cell));

        auto set_call = make_call(setter, span);
        set_call->operands.push_back(make_identifier(call.operands[1]->text, span));
        auto arrow = std::make_unique<Expr>();
        arrow->kind = ExprKind::Arrow;
        arrow->span = span;
        arrow->height = 4;
        arrow->operands.push_back(std::move(set_call));
        out.push_back(make_timer_effect("setTimeout", std::move(arrow), std::move(call.operands[2]),
                                        deps, span));
        return out;
    }
    const bool plain = statement.kind == StatementKind::Expression && call.operands.size() == 3 &&
                       call.type_args.empty() && call.operands[1] &&
                       (call.operands[1]->kind == ExprKind::Arrow || is_name(call.operands[1])) &&
                       is_delay(call.operands[2]);
    if (!plain) {
        fail(sink, statement, hook, hook + "(() => setOpen(false), 3000);");
        return out;
    }
    std::vector<std::string> deps;
    add_dep(deps, call.operands[2]);
    out.push_back(make_timer_effect(hook == "useTimeout" ? "setTimeout" : "setInterval",
                                    std::move(call.operands[1]), std::move(call.operands[2]), deps,
                                    span));
    return out;
}

void rewrite_component(ModuleItem& item, DiagnosticSink& sink) {
    for (std::size_t index = 0; index < item.body.size(); ++index) {
        Statement& statement = item.body[index];
        if (!statement.init || !is_timer_hook(callee_of(*statement.init))) {
            continue;
        }
        std::vector<Statement> replacement = expand(statement, sink);
        if (replacement.empty()) {
            continue;
        }
        item.body.erase(item.body.begin() + static_cast<std::ptrdiff_t>(index));
        item.body.insert(item.body.begin() + static_cast<std::ptrdiff_t>(index),
                         std::make_move_iterator(replacement.begin()),
                         std::make_move_iterator(replacement.end()));
        index += replacement.size() - 1;
    }
}

} // namespace

void rewrite_timer_hooks(Module& module, DiagnosticSink& sink) {
    // A developer-owned hook of the same name keeps its meaning (custom-hooks-v1.md).
    const bool shadowed = std::ranges::any_of(module.items, [](const ModuleItem& item) {
        return item.kind == ItemKind::Hook && is_timer_hook(item.name);
    });
    if (shadowed) {
        return;
    }
    for (ModuleItem& item : module.items) {
        if (item.kind == ItemKind::Component) {
            rewrite_component(item, sink);
        }
    }
}

} // namespace tessera::compiler::jsx::shim
