// SPDX-License-Identifier: MIT

// `Promise.all` / `race` / `allSettled` over a literal array of service calls (ADR-124 slice 6).

#include "async_join.hpp"
#include "fetch_chain.hpp"

#include <string>

namespace tessera::compiler::rules::arrow_detail {
namespace {

using jsx::Expr;
using jsx::ExprKind;

constexpr std::string_view kJoin = "TESSERA_JSX_ASYNC_JOIN";

} // namespace

bool is_join_call(const Expr& expr) {
    if (expr.kind != ExprKind::Call || expr.operands.empty() || !expr.operands[0]) {
        return false;
    }
    const Expr& callee = *expr.operands[0];
    return callee.kind == ExprKind::Member && callee.operands.size() == 1 && callee.operands[0] &&
           callee.operands[0]->kind == ExprKind::Identifier &&
           callee.operands[0]->text == "Promise" &&
           (callee.text == "all" || callee.text == "race" || callee.text == "allSettled");
}

const Expr* awaited_join(const Expr& statement) {
    const Expr* value = &statement;
    if (statement.kind == ExprKind::Const && statement.operands.size() == 1 &&
        statement.operands[0]) {
        value = statement.operands[0].get();
    }
    if (value->kind == ExprKind::Unary && value->text == "await" && value->operands.size() == 1 &&
        value->operands[0] && is_join_call(*value->operands[0])) {
        return value->operands[0].get();
    }
    return nullptr;
}

bool is_join_statement(const Expr& statement) {
    return awaited_join(statement) != nullptr;
}

JoinShape check_join(Context& ctx, const Expr& call, bool value_bound) {
    JoinShape shape;
    const std::string& kind = call.operands[0]->text;
    const auto reject = [&](std::string message, std::string help) {
        ctx.error(kJoin, std::move(message), call.span, std::move(help));
        return shape;
    };
    constexpr std::string_view kForm = "write `Promise.all([svc.a(), svc.b()])` over a literal "
                                       "array of 2 to 8 async service calls";
    if (call.operands.size() != 2 || !call.operands[1] ||
        call.operands[1]->kind != ExprKind::Array) {
        return reject("`Promise." + kind + "` takes a literal array of service calls",
                      std::string(kForm));
    }
    const Expr& list = *call.operands[1];
    if (list.operands.size() < 2 || list.operands.size() > kMaxJoinChildren) {
        return reject("`Promise." + kind + "` takes 2 to " + std::to_string(kMaxJoinChildren) +
                          " calls, not " + std::to_string(list.operands.size()),
                      "move a larger fan-out into a `bind::` method");
    }
    std::string first_type;
    bool fetches = false;
    for (const jsx::ExprPtr& member : list.operands) {
        // `fetch(url).then(r => r.json<T>())` is a call with a written type; a `race` over it has
        // its types compared by lowering, which spells them.
        if (member && is_fetch_read(ctx, *member)) {
            if (!check_fetch(ctx, *member->operands[0]->operands[0], member.get())) {
                return shape;
            }
            fetches = true;
            continue;
        }
        const services::ManifestMethod* method = nullptr;
        if (member && member->kind == ExprKind::Call && is_service_call(ctx, *member)) {
            const Symbol* symbol = ctx.out.find(member->operands[0]->operands[0]->text);
            for (const ServiceUseInfo& use : ctx.out.service_uses) {
                if (symbol != nullptr && use.name == symbol->name && use.decl != nullptr) {
                    method = use.decl->find_method(member->operands[0]->text);
                }
            }
        }
        if (method == nullptr || !method->async) {
            return reject("every member of `Promise." + kind +
                              "` is a call of an async method of a `useService` service, or a "
                              "`fetch(url).then(r => r.json<T>())`",
                          std::string(kForm));
        }
        const bool void_result = method->returns.empty() || method->returns == "void";
        if (void_result && (kind != "all" || value_bound)) {
            return reject("`" + method->name + "` returns no value, so `Promise." + kind +
                              "` has nothing to resolve to",
                          kind == "all" ? "await the `Promise.all` without binding its result"
                                        : "use `Promise.all` over the calls");
        }
        if (kind == "race") {
            if (first_type.empty()) {
                first_type = method->returns;
            } else if (first_type != method->returns) {
                return reject("`Promise.race` needs children of one type: `" + first_type +
                                  "` and `" + method->returns + "` differ",
                              "race calls that return the same type");
            }
        }
    }
    shape.ok = true;
    shape.children = list.operands.size();
    shape.tuple = kind != "race";
    shape.can_fail = kind != "allSettled";
    shape.race_type = first_type.empty() && fetches ? "fetched" : first_type;
    return shape;
}

} // namespace tessera::compiler::rules::arrow_detail
