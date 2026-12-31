// SPDX-License-Identifier: MIT

// Task<T> locals in async effects and handlers (issue #1524, ADR-104 decision 2) and the typed
// step helpers of ADR-124 decision 2/3 (async_steps.hpp): the `try` step shape and the
// optional-chaining nullability warning. See async_task.hpp.

#include "arrows_effects.hpp"
#include "async_join.hpp"
#include "async_steps.hpp"
#include "async_task.hpp"
#include "expr_walk.hpp"
#include "fetch_chain.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::rules::arrow_detail {
namespace {

using jsx::Expr;
using jsx::ExprKind;

const Expr* awaited_operand(const Expr& statement) {
    if (statement.kind == ExprKind::Unary && statement.text == "await" &&
        statement.operands.size() == 1 && statement.operands[0] &&
        statement.operands[0]->kind == ExprKind::Identifier) {
        return statement.operands[0].get();
    }
    if (statement.kind == ExprKind::Const && statement.operands.size() == 1 &&
        statement.operands[0] && statement.operands[0]->kind == ExprKind::Unary &&
        statement.operands[0]->text == "await" && statement.operands[0]->operands.size() == 1 &&
        statement.operands[0]->operands[0] &&
        statement.operands[0]->operands[0]->kind == ExprKind::Identifier) {
        return statement.operands[0]->operands[0].get();
    }
    return nullptr;
}

} // namespace

const services::ManifestMethod* async_service_method(const Context& ctx, const Expr& call) {
    if (!is_service_call(ctx, call)) {
        return nullptr;
    }
    const Expr& callee = *call.operands[0];
    const Symbol* receiver = ctx.out.find(callee.operands[0]->text);
    if (receiver == nullptr) {
        return nullptr;
    }
    for (const ServiceUseInfo& use : ctx.out.service_uses) {
        if (use.name == receiver->name && use.decl != nullptr) {
            const services::ManifestMethod* method = use.decl->find_method(callee.text);
            return method != nullptr && method->async ? method : nullptr;
        }
    }
    return nullptr;
}

bool is_task_binding_statement(const Context& ctx, const Expr& statement) {
    if (statement.kind != ExprKind::Const || !statement.array_pattern.empty() ||
        statement.operands.size() != 1 || !statement.operands[0]) {
        return false;
    }
    return async_service_method(ctx, *statement.operands[0]) != nullptr;
}

bool is_awaited_identifier_statement(const Expr& statement) {
    return awaited_operand(statement) != nullptr;
}

std::string_view awaited_identifier_name(const Expr& statement) {
    const Expr* operand = awaited_operand(statement);
    return operand != nullptr ? std::string_view(operand->text) : std::string_view{};
}

} // namespace tessera::compiler::rules::arrow_detail

namespace tessera::compiler::rules {
namespace {

using jsx::Expr;
using jsx::ExprKind;

constexpr std::string_view kAsync = "TESSERA_JSX_SUBSET_ASYNC";
constexpr std::string_view kType = "TESSERA_JSX_ASYNC_TYPE";

struct TaskLocal {
    std::string name;
    std::string type;
    jsx::Span span;
    bool consumed = false;
};

class TaskChecker {
public:
    explicit TaskChecker(Context& ctx)
        : ctx_(ctx) {}

    void check_arrow(const Expr& arrow) {
        if (!arrow.is_async) {
            return;
        }
        std::vector<TaskLocal> scope;
        scan_list(arrow.operands, scope, true);
    }

private:
    const TaskLocal* find_task(const std::vector<TaskLocal>& scope, std::string_view name) const {
        for (auto it = scope.rbegin(); it != scope.rend(); ++it) {
            if (it->name == name) {
                return &*it;
            }
        }
        return nullptr;
    }

    // Reports a use of a task local as a value. Called on every expression that is not the
    // allowed `await task` operand itself.
    void scan_reads(const Expr& expr, const std::vector<TaskLocal>& scope) {
        if (expr.kind == ExprKind::Identifier) {
            if (const TaskLocal* task = find_task(scope, expr.text); task != nullptr) {
                ctx_.error(kAsync,
                           "task local `" + task->name +
                               "` is only awaited: it cannot be read as a value",
                           expr.span, "write `await " + task->name + "` directly");
            }
            return;
        }
        if (expr.kind == ExprKind::Const && arrow_detail::is_task_binding_statement(ctx_, expr)) {
            ctx_.error(kAsync,
                       "a task local is only allowed at the top level of an async body or in a "
                       "try body",
                       expr.span, "move `const " + expr.text + " = ...;` to the top level");
        }
        auto visit = [&](const Expr& child) { scan_reads(child, scope); };
        for_each_child(expr, visit);
    }

    void scan_block(const Expr& block, std::vector<TaskLocal>& scope, bool allow_tasks) {
        if (block.kind != ExprKind::Block) {
            scan_reads(block, scope);
            return;
        }
        scan_list(block.operands, scope, allow_tasks);
    }

    void scan_list(const std::vector<jsx::ExprPtr>& statements, std::vector<TaskLocal>& scope,
                   bool allow_tasks) {
        const std::size_t base = scope.size();
        for (const jsx::ExprPtr& statement : statements) {
            if (!statement) {
                continue;
            }
            if (allow_tasks && arrow_detail::is_task_binding_statement(ctx_, *statement)) {
                const std::string& name = statement->text;
                if (ctx_.out.find(name) != nullptr) {
                    ctx_.error(kAsync,
                               "task local `" + name + "` shadows a component name; use a new name",
                               statement->span);
                    continue;
                }
                if (find_task(scope, name) != nullptr) {
                    ctx_.error(kAsync, "task local `" + name + "` shadows another task local",
                               statement->span, "use a different name");
                    continue;
                }
                const services::ManifestMethod* method =
                    arrow_detail::async_service_method(ctx_, *statement->operands[0]);
                scan_reads(*statement->operands[0], scope);
                if (method == nullptr) {
                    continue;
                }
                scope.push_back(TaskLocal{name, method->returns, statement->span, false});
                continue;
            }
            if (allow_tasks && arrow_detail::is_awaited_identifier_statement(*statement)) {
                const std::string_view target = arrow_detail::awaited_identifier_name(*statement);
                const auto found =
                    std::find_if(scope.begin(), scope.end(),
                                 [&](const TaskLocal& local) { return local.name == target; });
                if (found == scope.end()) {
                    ctx_.error(kAsync,
                               "`await " + std::string(target) +
                                   "` needs a task local declared earlier in this async body",
                               statement->span,
                               "write `const " + std::string(target) +
                                   " = svc.method(...);` before awaiting it, or await a service "
                                   "call or `sleep(ms)` directly");
                    continue;
                }
                if (found->consumed) {
                    ctx_.error(kAsync, "task local `" + found->name + "` is awaited more than once",
                               statement->span,
                               "a Task is single-consumer: await it once, or bind two tasks");
                    continue;
                }
                found->consumed = true;
                if (statement->kind == ExprKind::Const && !statement->text.empty() &&
                    (found->type.empty() || found->type == "void")) {
                    ctx_.error(kType,
                               "`" + statement->text + "` has no type: task `" + found->name +
                                   "` returns no value",
                               statement->span, "write `await " + found->name + ";` alone");
                }
                continue;
            }
            if (statement->kind == ExprKind::Try && statement->operands.size() == 3) {
                if (allow_tasks) {
                    scan_block(*statement->operands[0], scope, true);
                } else {
                    for (const jsx::ExprPtr& inner : statement->operands[0]->operands) {
                        if (inner) {
                            scan_reads(*inner, scope);
                        }
                    }
                }
                // No `await` is allowed in a catch or finally; scan_reads reports a task local
                // written there and any read of an outer one.
                for (std::size_t clause = 1; clause < 3; ++clause) {
                    if (!statement->operands[clause] ||
                        statement->operands[clause]->kind != ExprKind::Block) {
                        continue;
                    }
                    for (const jsx::ExprPtr& inner : statement->operands[clause]->operands) {
                        if (inner) {
                            scan_reads(*inner, scope);
                        }
                    }
                }
                continue;
            }
            scan_reads(*statement, scope);
        }
        if (!allow_tasks) {
            return;
        }
        for (std::size_t i = base; i < scope.size(); ++i) {
            if (!scope[i].consumed) {
                ctx_.error(kAsync,
                           "task local `" + scope[i].name +
                               "` is never awaited; a task must be awaited once",
                           scope[i].span,
                           "await it in this body, or call `await svc.method(...)` directly");
            }
        }
        scope.resize(base);
    }

    Context& ctx_;
};

} // namespace

void check_async_tasks(Context& ctx) {
    for (const ArrowInfo& info : ctx.out.arrows) {
        if (info.arrow == nullptr || !info.arrow->is_async) {
            continue;
        }
        if (info.role != ArrowRole::Effect && info.role != ArrowRole::InlineHandler &&
            info.role != ArrowRole::EventArrow) {
            continue;
        }
        TaskChecker(ctx).check_arrow(*info.arrow);
        arrow_detail::check_awaited_fetches(ctx, *info.arrow);
    }
}

} // namespace tessera::compiler::rules

namespace tessera::compiler::rules {
namespace {

using jsx::Expr;
using jsx::ExprKind;

bool is_void_type(const std::string& type) {
    return type.empty() || type == "void";
}

bool is_optional_type(const std::string& type) {
    return type.starts_with("optional<");
}

// The manifest method of `svc.method(...)` when it names a service binding, else null.
const services::ManifestMethod* method_of(const Context& ctx, const Expr& call) {
    if (!is_service_call(ctx, call) || call.operands.empty() || !call.operands[0] ||
        call.operands[0]->operands.empty()) {
        return nullptr;
    }
    const Expr& callee = *call.operands[0];
    const Symbol* symbol = ctx.out.find(callee.operands[0]->text);
    if (symbol == nullptr) {
        return nullptr;
    }
    for (const ServiceUseInfo& use : ctx.out.service_uses) {
        if (use.name == symbol->name && use.decl != nullptr) {
            return use.decl->find_method(callee.text);
        }
    }
    return nullptr;
}

// The first `?.` read of `base` anywhere inside `expr`, or null.
const Expr* find_optional_member(const Expr& expr, std::string_view base) {
    if (expr.kind == ExprKind::OptionalMember && !expr.operands.empty() && expr.operands[0] &&
        expr.operands[0]->kind == ExprKind::Identifier && expr.operands[0]->text == base) {
        return &expr;
    }
    const Expr* found = nullptr;
    auto visit = [&](const Expr& child) {
        if (found == nullptr) {
            found = find_optional_member(child, base);
        }
    };
    for_each_child(expr, visit);
    return found;
}

struct AwaitedBinding {
    std::string name;
    std::string type;
};

void collect_awaited_bindings(const Context& ctx, const std::vector<jsx::ExprPtr>& statements,
                              std::vector<AwaitedBinding>& out) {
    for (const jsx::ExprPtr& statement : statements) {
        if (!statement) {
            continue;
        }
        if (statement->kind == ExprKind::Try && statement->operands.size() == 3) {
            collect_awaited_bindings(ctx, statement->operands[0]->operands, out);
            continue;
        }
        if (statement->kind != ExprKind::Const || statement->operands.size() != 1 ||
            !statement->operands[0] || statement->text.empty()) {
            continue;
        }
        const Expr& value = *statement->operands[0];
        if (value.kind != ExprKind::Unary || value.text != "await" || value.operands.size() != 1 ||
            !value.operands[0]) {
            continue;
        }
        const services::ManifestMethod* method = method_of(ctx, *value.operands[0]);
        if (method != nullptr && !is_void_type(method->returns)) {
            out.push_back({statement->text, method->returns});
        }
    }
}

} // namespace

bool is_bound_await(const Context& ctx, const Expr& expr) {
    return expr.kind == ExprKind::Const && expr.operands.size() == 1 && expr.operands[0] &&
           arrow_detail::is_awaited_call(ctx, *expr.operands[0]);
}

bool holds_chain_or_await(const Expr& expr) {
    if (arrow_detail::chain_statement(expr) || arrow_detail::is_join_statement(expr)) {
        return true;
    }
    if (expr.kind == ExprKind::Unary && expr.text == "await") {
        return true;
    }
    bool found = false;
    auto visit = [&](const Expr& child) { found = found || holds_chain_or_await(child); };
    for_each_child(expr, visit);
    return found;
}

bool block_has_async_step(const Context& ctx, const Expr& block) {
    if (block.kind != ExprKind::Block) {
        return false;
    }
    for (const jsx::ExprPtr& statement : block.operands) {
        if (!statement) {
            continue;
        }
        if (arrow_detail::chain_statement(*statement) ||
            arrow_detail::is_join_statement(*statement) ||
            arrow_detail::is_await_sleep(ctx, *statement) ||
            arrow_detail::is_awaited_call(ctx, *statement) ||
            is_bound_await(ctx, *statement) ||
            arrow_detail::is_awaited_identifier_statement(*statement) ||
            arrow_detail::is_task_binding_statement(ctx, *statement)) {
            return true;
        }
        if (statement->kind == ExprKind::Try && statement->operands.size() == 3 &&
            block_has_async_step(ctx, *statement->operands[0])) {
            return true;
        }
    }
    return false;
}

void warn_optional_on_step(Context& ctx, const jsx::Expr& callback, std::string_view name,
                           const std::string& type) {
    if (is_void_type(type) || is_optional_type(type)) {
        return;
    }
    if (const Expr* access = find_optional_member(callback, name)) {
        ctx.warning("TESSERA_JSX_ASYNC_TYPE",
                    "`" + std::string(name) + "` is not optional (`" + type +
                        "`): `?.` has no null case here",
                    access->span, "use `.`, or make the step's result `optional<T>`");
    }
}

void check_optional_reads(Context& ctx, const jsx::Expr& arrow) {
    std::vector<AwaitedBinding> bindings;
    collect_awaited_bindings(ctx, arrow.operands, bindings);
    for (const AwaitedBinding& binding : bindings) {
        warn_optional_on_step(ctx, arrow, binding.name, binding.type);
    }
}

} // namespace tessera::compiler::rules
