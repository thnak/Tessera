// SPDX-License-Identifier: MIT

// See async_effects.hpp.

#include "async_effects.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::async_effect {
namespace {

constexpr std::string_view kAsync = "useAsyncEffect";
constexpr std::string_view kEffect = "useEffect";

// Issue #1524: a `void run();` statement of the `useEffect(() => { void run(); async function run()
// { ... } }, [deps])` spelling. Its operand is the call, checked by `rewrite_effect_wrapper`.
bool is_void_statement(const Expr& statement) {
    return statement.kind == ExprKind::Unary && statement.text == "void" &&
           statement.operands.size() == 1 && statement.operands[0] &&
           statement.operands[0]->kind == ExprKind::Call &&
           !statement.operands[0]->operands.empty() && statement.operands[0]->operands[0] &&
           statement.operands[0]->operands[0]->kind == ExprKind::Identifier;
}

// Whether a statement subtree holds an async-function declaration or a `void` unary: only the
// `useEffect` callback body may produce either, so any presence selects the wrapper spelling and
// is validated as a whole.
bool contains_wrapper_form(const Expr& expr) {
    if (expr.kind == ExprKind::AsyncFunction ||
        (expr.kind == ExprKind::Unary && expr.text == "void")) {
        return true;
    }
    for (const ExprPtr& operand : expr.operands) {
        if (operand && contains_wrapper_form(*operand)) {
            return true;
        }
    }
    for (const ObjectProperty& property : expr.properties) {
        if (property.value && contains_wrapper_form(*property.value)) {
            return true;
        }
    }
    return false;
}

enum class WrapperOutcome : std::uint8_t { NotApplicable, Rewritten, Rejected };

// `useEffect(() => { void run(); async function run() { ... } }, [deps])` (issue #1524): fold the
// async function's body into the effect arrow and mark it async, so the rules and lowering see
// exactly the `useAsyncEffect` form. Only the two statements are accepted in the wrapper body; any
// other shape is `TESSERA_JSX_SUBSET_ASYNC` with the accepted spelling in the help text.
WrapperOutcome rewrite_effect_wrapper(Expr& arrow, DiagnosticSink& sink) {
    if (arrow.kind != ExprKind::Arrow ||
        !std::any_of(arrow.operands.begin(), arrow.operands.end(), [](const ExprPtr& statement) {
            return statement && contains_wrapper_form(*statement);
        })) {
        return WrapperOutcome::NotApplicable;
    }
    constexpr std::string_view kForm =
        "write `useEffect(() => { void run(); async function run() { ... } }, [deps]);`";
    if (!arrow.arrow_block_body || !arrow.params.empty()) {
        sink.error("TESSERA_JSX_SUBSET_ASYNC",
                   "the `async function` effect form is a parameterless block arrow", arrow.span,
                   std::string(kForm));
        return WrapperOutcome::Rejected;
    }
    Expr* function = nullptr;
    const Expr* start = nullptr;
    for (const ExprPtr& statement : arrow.operands) {
        if (!statement) {
            continue;
        }
        if (statement->kind == ExprKind::AsyncFunction) {
            if (function != nullptr) {
                sink.error("TESSERA_JSX_SUBSET_ASYNC",
                           "an async effect declares one `async function`", statement->span,
                           std::string(kForm));
                return WrapperOutcome::Rejected;
            }
            function = statement.get();
        } else if (is_void_statement(*statement)) {
            if (start != nullptr) {
                sink.error("TESSERA_JSX_SUBSET_ASYNC",
                           "an async effect starts its `async function` once", statement->span,
                           std::string(kForm));
                return WrapperOutcome::Rejected;
            }
            start = statement.get();
        } else {
            sink.error("TESSERA_JSX_SUBSET_ASYNC",
                       "in the `async function` effect form the body is the `void run();` start "
                       "and the `async function run()` declaration, not other statements",
                       statement->span, std::string(kForm));
            return WrapperOutcome::Rejected;
        }
    }
    if (function == nullptr) {
        sink.error("TESSERA_JSX_SUBSET_ASYNC",
                   "`void` in a `useEffect` body starts the `async function` declared beside it",
                   start->span, std::string(kForm));
        return WrapperOutcome::Rejected;
    }
    if (start == nullptr) {
        sink.error("TESSERA_JSX_SUBSET_ASYNC",
                   "an `async function` declared in a `useEffect` body is started with `void " +
                       function->text + "();`",
                   function->span, std::string(kForm));
        return WrapperOutcome::Rejected;
    }
    const Expr& call = *start->operands[0];
    if (call.operands.size() != 1 || call.operands[0]->text != function->text) {
        sink.error("TESSERA_JSX_SUBSET_ASYNC",
                   "`void " + call.operands[0]->text + "()` does not start `async function " +
                       function->text + "()`",
                   start->span, std::string(kForm));
        return WrapperOutcome::Rejected;
    }
    arrow.is_async = true;
    // `function` points into `arrow.operands`: moving straight into `arrow.operands` would destroy
    // the source vector (and the function node holding it) before the move reads it. Lift the
    // statements out first, then replace the body. (This aliasing read gave an empty body under
    // MSVC's vector move assignment, so the rewritten effect was not an inline body.)
    std::vector<ExprPtr> body = std::move(function->operands);
    arrow.operands = std::move(body);
    return WrapperOutcome::Rewritten;
}

} // namespace

void rewrite_async_effects(Module& module, DiagnosticSink& sink) {
    bool rewrote = false;
    for (ModuleItem& item : module.items) {
        if (item.kind != ItemKind::Component && item.kind != ItemKind::Hook) {
            continue;
        }
        for (Statement& statement : item.body) {
            Expr* call = statement.init.get();
            if (call == nullptr || call->kind != ExprKind::Call || call->operands.empty() ||
                !call->operands[0] || call->operands[0]->kind != ExprKind::Identifier) {
                continue;
            }
            if (call->operands[0]->text == kAsync) {
                const bool form = call->operands.size() >= 3 && call->operands.size() <= 4 &&
                                  call->operands[1] && call->operands[1]->kind == ExprKind::Arrow &&
                                  call->operands[1]->is_async &&
                                  call->operands[1]->params.empty() &&
                                  (call->operands.size() == 3 || call->operands[3] != nullptr);
                if (!form) {
                    sink.error("TESSERA_REACT_HOOK_ARG",
                               "`useAsyncEffect` takes a parameterless async arrow, a dependency "
                               "array and an optional `onError` callback, and returns nothing",
                               call->span, "write `useAsyncEffect(async () => { ... }, [deps]);`");
                    item.valid = false;
                    continue;
                }
                call->operands[0]->text = std::string(kEffect);
                rewrote = true;
            } else if (call->operands[0]->text == kEffect && call->operands.size() >= 2 &&
                       call->operands[1] && call->operands[1]->kind == ExprKind::Arrow) {
                if (rewrite_effect_wrapper(*call->operands[1], sink) == WrapperOutcome::Rejected) {
                    item.valid = false;
                }
            }
        }
    }
    if (!rewrote) {
        return;
    }
    // The import binds the alias, not the hook the call became: rename it, or drop it when the
    // module already imports `useEffect`.
    const bool has_effect = std::ranges::any_of(module.items, [&](const ModuleItem& item) {
        return item.kind == ItemKind::Import &&
               std::ranges::any_of(item.names, [&](const ImportName& name) {
                   return name.name == kEffect && name.local() == kEffect;
               });
    });
    for (ModuleItem& item : module.items) {
        if (item.kind != ItemKind::Import) {
            continue;
        }
        if (has_effect) {
            std::erase_if(item.names, [&](const ImportName& name) { return name.name == kAsync; });
            continue;
        }
        for (ImportName& name : item.names) {
            if (name.name == kAsync) {
                name.name = std::string(kEffect);
                name.local_name.clear();
            }
        }
    }
}

} // namespace tessera::compiler::jsx::async_effect
