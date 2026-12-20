// SPDX-License-Identifier: MIT

// Declared-arrow classification (split out of arrows.cpp at the file-size limit): a
// `const f = ...` arrow is a native handler, an inline handler, or neither, and the async
// naming for a body the step splitter cannot place (issue #1533) lives here because it is a
// declared-handler decision.

#include "arrows_effects.hpp"
#include "expr_walk.hpp"
#include "reporter.hpp"

#include <algorithm>

namespace tessera::compiler::rules {
namespace {

using arrow_detail::holds_jump_or_return;
using arrow_detail::is_handler_body;
using arrow_detail::setter_only;
using arrow_detail::uses_async;
using jsx::Expr;
using jsx::ExprKind;

void add_arrow(Context& ctx, const Expr& arrow, ArrowRole role, std::string bind_id = {}) {
    if (ctx.out.find_arrow(&arrow) == nullptr) {
        ctx.out.arrows.push_back({&arrow, role, std::move(bind_id)});
    }
}

// Spec 9.3: the body of a native handler is its preview body: setter calls and animated `.set(...)`
// calls, then optionally a final `return <PureExpr>;`. Neither finding stops code generation, so
// both are warnings; lowering gives such a handler no preview.
void check_preview_body(Context& ctx, const jsx::Statement& statement) {
    const Expr& arrow = *statement.init;
    const std::string name = statement.names.empty() ? std::string() : statement.names[0];
    if (arrow.operands.empty()) {
        ctx.warning("TESSERA_REACT_NO_PREVIEW_BODY",
                    "native handler `" + name +
                        "` has an empty body, so the designer does nothing for its event",
                    statement.span,
                    "write the preview body: setter calls, and optionally a final `return`");
        return;
    }
    std::size_t count = arrow.operands.size();
    if (arrow.operands.back()->kind == ExprKind::Return) {
        --count;
    }
    // Issue #1533: a jump or an early return in a preview body is in the rules (the preview
    // walk lowers the same statements), so it previews exactly like the inline form.
    const bool in_rules =
        std::all_of(arrow.operands.begin(), arrow.operands.begin() + static_cast<long>(count),
                    [&](const jsx::ExprPtr& body) {
                        return body && arrow_detail::handler_statement(ctx, *body);
                    });
    if (!in_rules) {
        ctx.warning("TESSERA_REACT_PREVIEW_BODY",
                    "the body of native handler `" + name +
                        "` is not a preview body, so the designer does nothing for its event",
                    statement.span,
                    "keep only setter calls and a final `return <expression>;`; the C++ in "
                    "the protected region is the real behavior");
    }
}

} // namespace

void reclassify_interpreted_function_values(Context& ctx, const std::vector<jsx::Statement>& body) {
    // ADR-140 section 3.1 (#1797): in the interpreted tier a declared arrow whose role is `Other`
    // is a function value local, not a handler. The name resolver inlines its initializer like any
    // other `const` local, so reclassify the symbol; compiled units keep the error that
    // `classify_declared_arrow` reported above.
    if (ctx.module.tier != jsx::Tier::Interpreted) {
        return;
    }
    for (const jsx::Statement& statement : body) {
        if (statement.kind != jsx::StatementKind::Const || !statement.init ||
            statement.init->kind != jsx::ExprKind::Arrow) {
            continue;
        }
        const ArrowInfo* info = ctx.out.find_arrow(statement.init.get());
        if (info == nullptr || info->role != ArrowRole::Other) {
            continue;
        }
        for (Symbol& symbol : ctx.out.symbols) {
            if (symbol.kind == SymbolKind::Handler && symbol.statement < body.size() &&
                &body[symbol.statement] == &statement) {
                symbol.kind = SymbolKind::Local;
            }
        }
    }
}

void classify_declared_arrow(Context& ctx, const jsx::Statement& statement) {
    const Expr& arrow = *statement.init;
    if (arrow.is_async && !statement.bind_id.empty()) {
        ctx.error("TESSERA_JSX_SUBSET_ASYNC",
                  "an async handler is an inline body: a native `bind::` region cannot hold an "
                  "`await`",
                  statement.span, "remove the `bind::` annotation");
    }
    if (!statement.bind_id.empty()) {
        add_arrow(ctx, arrow, ArrowRole::NativeHandler, statement.bind_id);
        check_preview_body(ctx, statement);
    } else if (arrow.is_async || uses_async(arrow) ? is_handler_body(ctx, arrow)
                                                   : setter_only(ctx, arrow)) {
        add_arrow(ctx, arrow, ArrowRole::InlineHandler);
        arrow_detail::count_async_slot(ctx, arrow);
        arrow_detail::check_async_handler(ctx, arrow);
    } else if (arrow.is_async) {
        // Issue #1533: name a jump or an early return among the reasons, because the step
        // splitter cannot place one; the code stays the async one.
        const bool jumps =
            std::any_of(arrow.operands.begin(), arrow.operands.end(),
                        [](const jsx::ExprPtr& s) { return s && holds_jump_or_return(*s); });
        ctx.error("TESSERA_JSX_SUBSET_ASYNC",
                  jumps ? "an async handler body holds a `break`, `continue` or early `return;`: "
                          "a step boundary owns the body, so a jump cannot be placed"
                        : "this async handler body is not made of setter calls, `await`, `try` "
                          "and chains of async service calls",
                  statement.span,
                  jumps ? "guard the statements after the jump with `if` instead, or move the "
                          "loop into a sync handler"
                        : "an `await` in a `catch` or `finally` body, a loop or a promise helper "
                          "is not supported");
        add_arrow(ctx, arrow, ArrowRole::Other);
    } else if (ctx.module.tier == jsx::Tier::Interpreted) {
        // ADR-140 section 3.1 (#1797): in the interpreted tier an arrow that is neither a native
        // handler nor an inline setter handler is a function value (a local helper or closure).
        add_arrow(ctx, arrow, ArrowRole::Other);
    } else if (const jsx::Expr* timer = arrow_detail::find_timer_call(ctx, arrow)) {
        // ADR-124 decision 2, `setTimeout` row: a sync handler that starts a timer is named as the
        // timer form, not as a function value, because the sanctioned spelling is different.
        ctx.error("TESSERA_JSX_SUBSET_ASYNC",
                  "a timer started in a handler has no effect to end it", timer->span,
                  "use `await sleep(ms)` inside a `useAsyncEffect`, or start the timer in a "
                  "`useEffect` (ADR-104)");
        add_arrow(ctx, arrow, ArrowRole::Other);
    } else {
        const std::string name = statement.names.empty() ? std::string() : statement.names[0];
        ctx.error(
            "TESSERA_JSX_SUBSET_FUNCTION_VALUE",
            "function value `" + name +
                "` is a dynamic feature and is interpreted tier only (write a setter-only arrow "
                "or add `// Note: bind::<id>` in the compiled tier)",
            statement.span,
            "compile the unit for the interpreted tier (ADR-140), add `// Note: bind::<id>` on the "
            "line before it, or reduce the body to setter calls and conditional calls");
        add_arrow(ctx, arrow, ArrowRole::Other);
    }
}

} // namespace tessera::compiler::rules
