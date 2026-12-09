// SPDX-License-Identifier: MIT

// `useMemo`/`useCallback` desugaring (ADR-066 item 1; block-body memo ADR-111 item 2). Split out of
// `parser_component.cpp` when it reached the 500-line hard limit; the subject is the desugar, not
// the component body around it.

#include "hook_expansion_internal.hpp"
#include "parser_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <set>
#include <string>
#include <utility>

namespace tessera::compiler::jsx {
namespace {

// A folded memo may not grow without bound: a chain `a = b + b; b = c + c; ...` doubles at every
// link, so the inlined expression is capped by node count as well as by nesting depth.
constexpr std::size_t kMaxFoldedNodes = 2048;

// Counts nodes and records the arrow parameters of `expr`. Returns false on a node kind the fold
// does not copy (JSX carries its own heights and bindings, so a memo that builds markup stays an
// error rather than being half-inlined).
bool survey(const Expr& expr, std::size_t& nodes, std::set<std::string>& arrow_params) {
    if (expr.kind == ExprKind::Jsx || ++nodes > kMaxFoldedNodes) {
        return false;
    }
    for (const std::string& param : expr.params) {
        arrow_params.insert(param);
    }
    for (const ExprPtr& operand : expr.operands) {
        if (operand && !survey(*operand, nodes, arrow_params)) {
            return false;
        }
    }
    for (const ObjectProperty& property : expr.properties) {
        if (property.value && !survey(*property.value, nodes, arrow_params)) {
            return false;
        }
    }
    return expr.spread_base == nullptr || survey(*expr.spread_base, nodes, arrow_params);
}

// Replaces every read of `name` under `slot` with a copy of `initializer`. The copy keeps the span
// of the initializer, not of the read: a diagnostic or an editor reference on the folded expression
// then points at text that spells the name it shows (the shared hook-expansion substitution
// restamps the use site, which suits generated code but not a span the index checks against the
// source).
void inline_local(ExprPtr& slot, const std::string& name, const Expr& initializer) {
    if (!slot) {
        return;
    }
    if (slot->kind == ExprKind::Identifier && slot->text == name) {
        slot = internal::clone_expr(initializer);
        return;
    }
    for (ExprPtr& operand : slot->operands) {
        inline_local(operand, name, initializer);
    }
    for (ObjectProperty& property : slot->properties) {
        inline_local(property.value, name, initializer);
    }
    inline_local(slot->spread_base, name, initializer);
}

// Restores `Expr::height` after substitution, which moves subtrees without updating it.
std::uint32_t refresh_height(Expr& expr) {
    std::uint32_t tallest = 0;
    for (ExprPtr& operand : expr.operands) {
        if (operand) {
            tallest = std::max(tallest, refresh_height(*operand));
        }
    }
    for (ObjectProperty& property : expr.properties) {
        if (property.value) {
            tallest = std::max(tallest, refresh_height(*property.value));
        }
    }
    if (expr.spread_base) {
        tallest = std::max(tallest, refresh_height(*expr.spread_base));
    }
    expr.height = tallest + 1;
    return expr.height;
}

// A guard clause: `if (c) { return a; }` with no `else`, the one control-flow form a memo body may
// hold (ADR-111 item 2). It folds into a conditional over the rest of the body.
bool is_guard_return(const Expr* statement) {
    if (statement == nullptr || statement->kind != ExprKind::If ||
        statement->operands.size() != 2 || !statement->operands[0] || !statement->operands[1]) {
        return false;
    }
    const Expr& block = *statement->operands[1];
    return block.kind == ExprKind::Block && block.operands.size() == 1 && block.operands[0] &&
           block.operands[0]->kind == ExprKind::Return && block.operands[0]->operands.size() == 1 &&
           block.operands[0]->operands[0] != nullptr;
}

// `() => { const a = <E1>; const b = <E2>; return <R>; }` as the one expression `<R>` with `b` then
// `a` inlined. Substituting in reverse order lets a later local read an earlier one. The fold
// refuses (null) when it could change meaning or size: a statement other than `const` before the
// final `return`, a repeated local, a local that an inner arrow parameter shadows (the shared
// substitution does not model that shadowing), markup, or a result over the node and depth caps.
ExprPtr fold_block_memo(const Expr& arrow, std::size_t max_depth) {
    if (!arrow.params.empty() || arrow.operands.empty()) {
        return nullptr;
    }
    const std::size_t last = arrow.operands.size() - 1;
    const Expr* ret = arrow.operands[last].get();
    if (ret == nullptr || ret->kind != ExprKind::Return || ret->operands.size() != 1 ||
        !ret->operands[0]) {
        return nullptr;
    }
    std::size_t nodes = 0;
    std::set<std::string> arrow_params;
    std::set<std::string> names;
    for (std::size_t i = 0; i < last; ++i) {
        const Expr* local = arrow.operands[i].get();
        if (is_guard_return(local)) {
            if (!survey(*local->operands[0], nodes, arrow_params) ||
                !survey(*local->operands[1]->operands[0]->operands[0], nodes, arrow_params)) {
                return nullptr;
            }
            continue;
        }
        if (local == nullptr || local->kind != ExprKind::Const || local->operands.size() != 1 ||
            !local->operands[0] || !names.insert(local->text).second ||
            !survey(*local->operands[0], nodes, arrow_params)) {
            return nullptr;
        }
    }
    if (!survey(*ret->operands[0], nodes, arrow_params)) {
        return nullptr;
    }
    for (const std::string& name : names) {
        if (arrow_params.count(name) != 0) {
            return nullptr;
        }
    }
    ExprPtr value = internal::clone_expr(*ret->operands[0]);
    for (std::size_t i = last; i-- > 0;) {
        const Expr& local = *arrow.operands[i];
        if (is_guard_return(&local)) {
            // `if (c) return a;` before the tail is `c ? a : <tail>`.
            auto choice = std::make_unique<Expr>();
            choice->kind = ExprKind::Conditional;
            choice->span = local.span;
            choice->operands.push_back(internal::clone_expr(*local.operands[0]));
            choice->operands.push_back(
                internal::clone_expr(*local.operands[1]->operands[0]->operands[0]));
            choice->operands.push_back(std::move(value));
            value = std::move(choice);
            continue;
        }
        inline_local(value, local.text, *local.operands[0]);
    }
    if (refresh_height(*value) > max_depth) {
        return nullptr;
    }
    // Growth by repeated inlining is bounded by re-counting the result.
    std::size_t result_nodes = 0;
    std::set<std::string> ignored;
    return survey(*value, result_nodes, ignored) ? std::move(value) : nullptr;
}

} // namespace

// ADR-066 item 1: the safe forms of `useMemo` and `useCallback` (react-compat.md section 4.2).
//
//   const v = useMemo(() => <PureExpr>, [deps]);   ->  const v = <PureExpr>;
//   const f = useCallback(() => <body>, [deps]);   ->  const f = () => <body>;
//
// The memo's only effect in React is skipping a recomputation, which a pure inlined expression does
// not need; the callback's only effect is a stable identity, which nothing in this model observes.
// Desugaring here rather than in the rules means every later pass sees the ordinary form it already
// handles, so there is no second path to keep in step.
//
// The dependency list is dropped here but recorded on the statement (issue #829), so the rules pass
// can compare it with the inferred reactive set. An absent array (`useMemo(() => x)`) is accepted,
// with or without a second argument (issue #829 decision 3); the record says whether one was
// written.
//
// A form outside the two shapes is left alone, so the rules report `TESSERA_REACT_UNSUPPORTED_API`
// with the message that names the accepted spelling.
void Parser::desugar_memo_or_callback(Statement& statement) {
    if (statement.kind != StatementKind::Const || statement.array_pattern ||
        statement.names.size() != 1 || !statement.init || statement.init->kind != ExprKind::Call) {
        return;
    }
    const Expr& call = *statement.init;
    if (call.operands.size() < 2 || call.operands.size() > 3 ||
        call.operands[0]->kind != ExprKind::Identifier) {
        return;
    }
    const std::string_view name = call.operands[0]->text;
    const bool memo = name == "useMemo";
    if (!memo && name != "useCallback") {
        return;
    }
    // The wrapped value is the first argument and must be an arrow. The second, when written, is
    // the dependency list, which the desugared form does not carry (the value is recomputed on
    // every update, which is what a pure expression costs).
    const Expr* wrapped = call.operands[1].get();
    if (wrapped == nullptr || wrapped->kind != ExprKind::Arrow) {
        return;
    }
    const bool has_array = call.operands.size() == 3;
    if (has_array && call.operands[2]->kind != ExprKind::Array) {
        return;
    }
    // A memo with an expression body inlines that expression. A block body is a value only in the
    // safe shape of ADR-111 (`const` locals then one `return`), which is folded into one expression
    // so every later pass still sees an ordinary `const v = <PureExpr>;`; any other block is left
    // alone. A callback keeps whatever body it has, because the arrow IS the handler.
    ExprPtr folded;
    if (memo) {
        if (wrapped->arrow_block_body) {
            folded = fold_block_memo(*wrapped, limits_.max_nesting_depth);
            if (!folded) {
                return;
            }
        } else if (wrapped->operands.size() != 1) {
            return;
        }
    }
    // Issue #829: the list is no longer silently dropped. Record it on the statement so the rules
    // pass can compare it with the inferred reactive set; the desugar itself does not change. An
    // element that is not a plain name is recorded only as its span, and the rules report the hard
    // error (the parser has no component symbol table to name what a `[a.b]` element would mean,
    // and the rules pass owns the `useEffect` rule this one mirrors).
    statement.memo_hook = std::string(name);
    statement.memo_array = has_array;
    if (has_array) {
        statement.memo_deps_span = call.operands[2]->span;
        for (const ExprPtr& element : call.operands[2]->operands) {
            if (element == nullptr) {
                continue;
            }
            if (element->kind != ExprKind::Identifier) {
                if (statement.memo_deps_error_span.length == 0) {
                    statement.memo_deps_error_span = element->span;
                }
                continue;
            }
            statement.memo_deps.push_back({element->text, element->span});
        }
    }
    // Move the wrapped arrow out of the call and make it the statement's initializer. For a memo
    // the arrow's single expression becomes the initializer directly, so the local is inlined like
    // any other `const`.
    ExprPtr& call_init = statement.init;
    if (memo) {
        statement.init =
            folded ? std::move(folded) : std::move(call_init->operands[1]->operands[0]);
    } else {
        statement.init = std::move(call_init->operands[1]);
    }
}

} // namespace tessera::compiler::jsx
