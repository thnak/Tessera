// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
#include "shim_timers.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";

bool is_timer_hook(std::string_view name) {
    return name == "useTimeout" || name == "useInterval" || name == "useDebouncedValue" ||
           name == "useNow";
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

// ADR-104 follow-up 4 (issue #1526): the optional `{ keepAlive: true }` argument of a timer hook.
enum class KeepAliveOption : std::uint8_t { Invalid, Off, On };

KeepAliveOption keep_alive_option(const Expr* options) {
    if (options == nullptr) {
        return KeepAliveOption::Off;
    }
    if (options->kind != ExprKind::Object || options->spread_base != nullptr ||
        !options->computed_keys.empty() || options->properties.size() != 1) {
        return KeepAliveOption::Invalid;
    }
    const ObjectProperty& property = options->properties.front();
    if (property.key != "keepAlive" || !property.value ||
        property.value->kind != ExprKind::Boolean) {
        return KeepAliveOption::Invalid;
    }
    return property.value->boolean ? KeepAliveOption::On : KeepAliveOption::Off;
}

ExprPtr keep_alive_argument(Expr& call, KeepAliveOption option) {
    // The options are always the hook call's last operand: the third for `useNow(ms, options)`
    // and the fourth for the callback hooks.
    if (option != KeepAliveOption::On || call.operands.size() < 3) {
        return nullptr;
    }
    return std::move(call.operands.back());
}

void add_dep(std::vector<std::string>& deps, const ExprPtr& expr) {
    if (is_name(expr) && std::ranges::find(deps, expr->text) == deps.end()) {
        deps.push_back(expr->text);
    }
}

// `useEffect(() => { <timer>(<callback>, <ms>[, options]); }, [deps])`; the callback, delay and
// options are the author's own nodes, so a diagnostic inside them still points at the source.
Statement make_timer_effect(const char* timer, ExprPtr callback, ExprPtr delay, ExprPtr options,
                            const std::vector<std::string>& deps, const Span& span) {
    auto call = make_call(timer, span);
    call->height = std::max({call->height, callback->height + 1, delay->height + 1});
    call->operands.push_back(std::move(callback));
    call->operands.push_back(std::move(delay));
    if (options) {
        call->height = std::max(call->height, options->height + 1);
        call->operands.push_back(std::move(options));
    }
    Statement effect = make_effect(std::move(call), nullptr, deps, span);
    return effect;
}

bool fail(DiagnosticSink& sink, const Statement& statement, std::string_view hook,
          std::string_view form) {
    sink.error(kForm, "`" + std::string(hook) + "` is not written in its accepted form",
               statement.span, "write `" + std::string(form) + "`");
    return false;
}

// The names an expression reads, for the effect's dependency list: identifiers, but not a callee
// (`floor(x)`) nor a member's property name. False when it holds an arrow, which is no period.
bool collect_reads(const Expr& expr, std::vector<std::string>& deps) {
    if (expr.kind == ExprKind::Arrow) {
        return false;
    }
    if (expr.kind == ExprKind::Identifier) {
        if (std::ranges::find(deps, expr.text) == deps.end()) {
            deps.push_back(expr.text);
        }
        return true;
    }
    for (std::size_t index = 0; index < expr.operands.size(); ++index) {
        const ExprPtr& operand = expr.operands[index];
        const bool callee = expr.kind == ExprKind::Call && index == 0 && is_name(operand);
        if (operand && !callee && !collect_reads(*operand, deps)) {
            return false;
        }
    }
    return true;
}

// Issue #1611: `const now = useNow(ms);` is a float state cell plus an effect whose one statement
// is the clock intrinsic `tesseraClock(setter, ms)` (the `startTimer` of method `now`): it writes
// the host clock into the cell when the effect runs and then every `ms`, or only once for
// `ms <= 0`. `ms` is an expression of props and state, whose reads are the effect's
// dependencies, so `useNow(running ? 1000 : 0)` starts and stops the tick.
std::vector<Statement> expand_now(Statement& statement, DiagnosticSink& sink) {
    Expr& call = *statement.init;
    std::vector<Statement> out;
    const bool plain = statement.kind == StatementKind::Const && !statement.array_pattern &&
                       statement.object_pattern.empty() && statement.names.size() == 1 &&
                       (call.operands.size() == 2 || call.operands.size() == 3) &&
                       call.type_args.empty() && call.operands[1];
    const KeepAliveOption keep_option =
        keep_alive_option(call.operands.size() == 3 ? call.operands[2].get() : nullptr);
    std::vector<std::string> deps;
    if (!plain || keep_option == KeepAliveOption::Invalid ||
        !collect_reads(*call.operands[1], deps)) {
        fail(sink, statement, "useNow", "const now = useNow(running ? 1000 : 0);");
        return out;
    }
    ExprPtr options = keep_alive_argument(call, keep_option);
    const Span span = statement.span;
    const std::string name = statement.names.front();
    const std::string setter = "tesseraNow_" + name;

    // The initial value is a fixed preview instant, 2026-01-01T00:00:00Z in Unix ms (a float
    // literal: the cell is `double`). A design-time preview runs no effect and has no clock, so it
    // shows this deterministic "now"; at run time the effect overwrites it on mount.
    auto preview_now = std::make_unique<Expr>();
    preview_now->kind = ExprKind::Number;
    preview_now->span = span;
    preview_now->text = "1767225600000.0";
    auto initial = make_call("useState", span);
    initial->operands.push_back(std::move(preview_now));
    Statement cell = make_const(name, std::move(initial), span);
    cell.names.push_back(setter);
    cell.array_pattern = true;
    out.push_back(std::move(cell));

    auto tick = make_call("tesseraClock", span);
    tick->operands.push_back(make_identifier(setter, span));
    tick->height = std::max(tick->height, call.operands[1]->height + 1);
    tick->operands.push_back(std::move(call.operands[1]));
    if (options) {
        tick->height = std::max(tick->height, options->height + 1);
        tick->operands.push_back(std::move(options));
    }
    out.push_back(make_effect(std::move(tick), nullptr, deps, span));
    return out;
}

// Returns the statements replacing `statement`, or empty (after reporting) to keep it.
std::vector<Statement> expand(Statement& statement, DiagnosticSink& sink) {
    Expr& call = *statement.init;
    const std::string hook(callee_of(call));
    const Span span = statement.span;
    std::vector<Statement> out;
    if (hook == "useNow") {
        return expand_now(statement, sink);
    }
    if (hook == "useDebouncedValue") {
        const bool plain = statement.kind == StatementKind::Const && !statement.array_pattern &&
                           statement.object_pattern.empty() && statement.names.size() == 1 &&
                           (call.operands.size() == 3 || call.operands.size() == 4) &&
                           call.type_args.size() == 1 && is_name(call.operands[1]) &&
                           is_delay(call.operands[2]);
        const KeepAliveOption keep_option =
            keep_alive_option(call.operands.size() == 4 ? call.operands[3].get() : nullptr);
        if (!plain || keep_option == KeepAliveOption::Invalid) {
            fail(sink, statement, hook, "const d = useDebouncedValue<string>(query, 300);");
            return out;
        }
        ExprPtr options = keep_alive_argument(call, keep_option);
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
                                        std::move(options), deps, span));
        return out;
    }
    const bool plain = statement.kind == StatementKind::Expression &&
                       (call.operands.size() == 3 || call.operands.size() == 4) &&
                       call.type_args.empty() && call.operands[1] &&
                       (call.operands[1]->kind == ExprKind::Arrow || is_name(call.operands[1])) &&
                       is_delay(call.operands[2]);
    const KeepAliveOption keep_option =
        keep_alive_option(call.operands.size() == 4 ? call.operands[3].get() : nullptr);
    if (!plain || keep_option == KeepAliveOption::Invalid) {
        fail(sink, statement, hook, hook + "(() => setOpen(false), 3000);");
        return out;
    }
    ExprPtr options = keep_alive_argument(call, keep_option);
    std::vector<std::string> deps;
    add_dep(deps, call.operands[2]);
    out.push_back(make_timer_effect(hook == "useTimeout" ? "tesseraTimeout" : "tesseraInterval",
                                    std::move(call.operands[1]), std::move(call.operands[2]),
                                    std::move(options), deps, span));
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
