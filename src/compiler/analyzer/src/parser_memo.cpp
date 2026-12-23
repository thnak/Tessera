// SPDX-License-Identifier: MIT

// `useMemo`/`useCallback` desugaring (ADR-066 item 1; block-body memo ADR-111 item 2, extended by
// issue #1533 slice D with pure `if`/`else` control flow). Split out of `parser_component.cpp` when
// it reached the 500-line hard limit; the subject is the desugar, not the component body around it.

#include "hook_expansion_internal.hpp"
#include "parser_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx {
namespace {

// A folded memo may not grow without bound: a chain `a = b + b; b = c + c; ...` doubles at every
// link, so the inlined expression is capped by node count as well as by nesting depth.
constexpr std::size_t kMaxFoldedNodes = 2048;

// Counts nodes and records the arrow parameters of `expr`. Returns false on a node kind the fold
// does not copy faithfully: JSX carries its own heights and bindings (so a memo that builds markup
// stays an error rather than being half-inlined). A record spread base and computed keys are
// children like any other, cloned and substituted below, so a memo may carry them.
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
    for (const ExprPtr& key : expr.computed_keys) {
        if (key && !survey(*key, nodes, arrow_params)) {
            return false;
        }
    }
    if (expr.spread_base && !survey(*expr.spread_base, nodes, arrow_params)) {
        return false;
    }
    for (const ExprPtr& part : expr.spread_parts) {
        if (part && !survey(*part, nodes, arrow_params)) {
            return false;
        }
    }
    return true;
}

// Replaces every read of `name` under `slot` with a copy of `initializer`. The copy keeps the span
// of the initializer, not of the read: a diagnostic or an editor reference on the folded expression
// then points at text that spells the name it shows (the shared hook-expansion substitution
// restamps the use site, which suits generated code but not a span the index checks against the
// source). An inner arrow that binds `name` shadows it for its whole body, so the substitution
// stops there; the top-level shadow refusal in `fold_block_memo` covers the common case, and this
// stop keeps a nested arrow from being rewritten under a parameter it binds.
void inline_local(ExprPtr& slot, const std::string& name, const Expr& initializer) {
    if (!slot) {
        return;
    }
    if (slot->kind == ExprKind::Identifier && slot->text == name) {
        slot = internal::clone_expr(initializer);
        return;
    }
    if (slot->kind == ExprKind::Arrow &&
        std::find(slot->params.begin(), slot->params.end(), name) != slot->params.end()) {
        return;
    }
    for (ExprPtr& operand : slot->operands) {
        inline_local(operand, name, initializer);
    }
    for (ObjectProperty& property : slot->properties) {
        inline_local(property.value, name, initializer);
    }
    inline_local(slot->spread_base, name, initializer);
    for (ExprPtr& part : slot->spread_parts) {
        inline_local(part, name, initializer);
    }
    for (ExprPtr& key : slot->computed_keys) {
        inline_local(key, name, initializer);
    }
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
    for (ExprPtr& part : expr.spread_parts) {
        if (part) {
            tallest = std::max(tallest, refresh_height(*part));
        }
    }
    for (ExprPtr& key : expr.computed_keys) {
        if (key) {
            tallest = std::max(tallest, refresh_height(*key));
        }
    }
    expr.height = tallest + 1;
    return expr.height;
}

// Whether a freshly substituted value stays inside the caps. The node count is re-surveyed after
// every substitution, not only at the end, so a doubling chain is refused at the link that crosses
// the cap instead of after its (exponential) full expansion has been allocated.
bool within_caps(const Expr& expr, std::size_t max_depth) {
    if (refresh_height(const_cast<Expr&>(expr)) > max_depth) {
        return false;
    }
    std::size_t nodes = 0;
    std::set<std::string> ignored;
    return survey(expr, nodes, ignored);
}

// One `const` local of a memo block: its name and the value it stands for, with every local in
// scope at its declaration already substituted into it.
struct FoldLocal {
    std::string name;
    ExprPtr value;
};

using StatementList = std::vector<const Expr*>;

// `const x = list.reduce((x, item) => ..., init)`, what parser_accumulation.cpp writes.
bool is_fold_over_itself(const Expr& local) {
    const Expr& value = *local.operands[0];
    if (value.kind != ExprKind::Call || value.operands.size() != 3 || !value.operands[0] ||
        !value.operands[1]) {
        return false;
    }
    const Expr& callee = *value.operands[0];
    const Expr& arrow = *value.operands[1];
    return callee.kind == ExprKind::Member && callee.text == "reduce" &&
           arrow.kind == ExprKind::Arrow && arrow.params.size() == 2 &&
           arrow.params[0] == local.text;
}

// The expression a statement list folds to, or null when it is not a pure return list. `env`
// holds the locals already in scope, oldest first; a guard or branch folds against a copy of the
// environment visible at the `if`, so a local declared inside one branch is visible only there.
// A name may not repeat: the substitution model has one value per name, so a second declaration
// would make every later read ambiguous. Statements after a `return`, or after a both-returning
// `if`/`else`, are unreachable and refused rather than skipped, because folding them away silently
// would hide a dead setter call the author believes runs.
ExprPtr fold_block(const StatementList& statements, std::vector<FoldLocal>& env,
                   std::set<std::string>& arrow_params, std::size_t max_depth);

// Folds one branch body. A `Block` wraps `if` branches (the parser normalizes a bare statement into
// a one-statement block); an `else if` chain nests the `If` itself as the else operand, which is
// a one-statement list. Either way the branch folds over a copy of the visible environment.
ExprPtr fold_branch(const Expr& branch, const std::vector<FoldLocal>& prefix,
                    std::set<std::string>& arrow_params, std::size_t max_depth) {
    std::vector<FoldLocal> env;
    env.reserve(prefix.size());
    for (const FoldLocal& local : prefix) {
        env.push_back(FoldLocal{local.name, internal::clone_expr(*local.value)});
    }
    if (branch.kind == ExprKind::If) {
        return fold_block(StatementList{&branch}, env, arrow_params, max_depth);
    }
    if (branch.kind != ExprKind::Block) {
        return nullptr;
    }
    StatementList statements;
    statements.reserve(branch.operands.size());
    for (const ExprPtr& statement : branch.operands) {
        statements.push_back(statement.get());
    }
    return fold_block(statements, env, arrow_params, max_depth);
}

ExprPtr fold_block(const StatementList& statements, std::vector<FoldLocal>& env,
                   std::set<std::string>& arrow_params, std::size_t max_depth) {
    for (std::size_t i = 0; i < statements.size(); ++i) {
        const Expr* statement = statements[i];
        if (statement == nullptr) {
            return nullptr;
        }
        if (statement->kind == ExprKind::Const) {
            // `const [a, b] = ...` (array pattern) and a missing value have no one-value form.
            if (!statement->array_pattern.empty() || statement->operands.size() != 1 ||
                !statement->operands[0]) {
                return nullptr;
            }
            std::size_t nodes = 0;
            std::set<std::string> bound;
            if (!survey(*statement->operands[0], nodes, bound)) {
                return nullptr;
            }
            // The accumulating loop form binds its accumulator as the `reduce` parameter under the
            // local's own name. The local is not in scope inside its own value, so that binding
            // shadows nothing and the substitution never reaches it.
            if (is_fold_over_itself(*statement)) {
                bound.erase(statement->text);
            }
            arrow_params.insert(bound.begin(), bound.end());
            for (const FoldLocal& local : env) {
                if (local.name == statement->text) {
                    return nullptr;
                }
            }
            ExprPtr value = internal::clone_expr(*statement->operands[0]);
            // Substitute the locals in scope now, newest first, so a read of an earlier local
            // resolves to that local's value rather than to a name the fold is about to drop.
            for (std::size_t j = env.size(); j-- > 0;) {
                inline_local(value, env[j].name, *env[j].value);
            }
            if (!within_caps(*value, max_depth)) {
                return nullptr;
            }
            env.push_back(FoldLocal{statement->text, std::move(value)});
            continue;
        }
        if (statement->kind == ExprKind::Return) {
            if (i + 1 != statements.size() || statement->operands.size() != 1 ||
                !statement->operands[0]) {
                return nullptr;
            }
            std::size_t nodes = 0;
            if (!survey(*statement->operands[0], nodes, arrow_params)) {
                return nullptr;
            }
            ExprPtr value = internal::clone_expr(*statement->operands[0]);
            for (std::size_t j = env.size(); j-- > 0;) {
                inline_local(value, env[j].name, *env[j].value);
            }
            return within_caps(*value, max_depth) ? std::move(value) : nullptr;
        }
        if (statement->kind == ExprKind::If) {
            if (statement->operands.size() < 2 || statement->operands.size() > 3 ||
                !statement->operands[0] || !statement->operands[1] ||
                (statement->operands.size() == 3 && !statement->operands[2])) {
                return nullptr;
            }
            std::size_t nodes = 0;
            if (!survey(*statement->operands[0], nodes, arrow_params)) {
                return nullptr;
            }
            ExprPtr condition = internal::clone_expr(*statement->operands[0]);
            for (std::size_t j = env.size(); j-- > 0;) {
                inline_local(condition, env[j].name, *env[j].value);
            }
            if (!within_caps(*condition, max_depth)) {
                return nullptr;
            }
            if (statement->operands.size() == 2) {
                // A guard: `if (c) { ... return a; }` with no `else` is `c ? a : <rest>`. The
                // then-branch must return on this path, and the rest of the block must still
                // produce the value the guard did not.
                if (i + 1 == statements.size()) {
                    return nullptr;
                }
                ExprPtr taken = fold_branch(*statement->operands[1], env, arrow_params, max_depth);
                if (!taken) {
                    return nullptr;
                }
                StatementList rest(statements.begin() + static_cast<std::ptrdiff_t>(i + 1),
                                   statements.end());
                ExprPtr tail = fold_block(rest, env, arrow_params, max_depth);
                if (!tail) {
                    return nullptr;
                }
                auto choice = std::make_unique<Expr>();
                choice->kind = ExprKind::Conditional;
                choice->span = statement->span;
                choice->operands.push_back(std::move(condition));
                choice->operands.push_back(std::move(taken));
                choice->operands.push_back(std::move(tail));
                return within_caps(*choice, max_depth) ? std::move(choice) : nullptr;
            }
            // `if`/`else` where both branches return: `c ? <then> : <else>`. Each branch folds
            // against the environment visible at the `if`; a branch that falls through refuses,
            // because the value the tail needs has no expression form.
            ExprPtr taken = fold_branch(*statement->operands[1], env, arrow_params, max_depth);
            if (!taken) {
                return nullptr;
            }
            ExprPtr other = fold_branch(*statement->operands[2], env, arrow_params, max_depth);
            if (!other) {
                return nullptr;
            }
            auto choice = std::make_unique<Expr>();
            choice->kind = ExprKind::Conditional;
            choice->span = statement->span;
            choice->operands.push_back(std::move(condition));
            choice->operands.push_back(std::move(taken));
            choice->operands.push_back(std::move(other));
            if (!within_caps(*choice, max_depth)) {
                return nullptr;
            }
            // Statements after a both-returning `if`/`else` are unreachable; the fold refuses
            // them rather than dropping them, exactly as after a `return`.
            return i + 1 == statements.size() ? std::move(choice) : nullptr;
        }
        // Any other statement — an expression statement (a setter or service call), a loop, `try`,
        // a `switch`, a bare inner block — keeps the refusal. `let`/`var` never reaches here: the
        // parser rejects them where a value is expected.
        return nullptr;
    }
    // The block ended without a `return` the tail can use.
    return nullptr;
}

// `() => { ... }` as the one expression the body computes, or null when the body is outside the
// pure shapes issue #1533 slice D accepts: `const` locals, a final `return <expr>;`, and `if`
// guards or `if`/`else` whose branches each end in a return (an `else if` chain recurses through
// the nested `If`). Two refusals guard the substitution itself: a repeated local name, and a local
// an inner arrow parameter shadows. The caps are re-checked on the folded result as a whole, so a
// value built branch by branch is still bounded by node count and depth.
ExprPtr fold_block_memo(const Expr& arrow, std::size_t max_depth) {
    if (!arrow.params.empty() || arrow.operands.empty()) {
        return nullptr;
    }
    StatementList statements;
    statements.reserve(arrow.operands.size());
    for (const ExprPtr& statement : arrow.operands) {
        statements.push_back(statement.get());
    }
    std::vector<FoldLocal> env;
    std::set<std::string> arrow_params;
    ExprPtr value = fold_block(statements, env, arrow_params, max_depth);
    if (!value) {
        return nullptr;
    }
    for (const FoldLocal& local : env) {
        if (arrow_params.count(local.name) != 0) {
            return nullptr;
        }
    }
    return within_caps(*value, max_depth) ? std::move(value) : nullptr;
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
    // pure shapes of ADR-111 item 2 as extended by slice D (`const` locals, a final `return`, and
    // guards or both-returning `if`/`else`), which is folded into one expression so every later
    // pass still sees an ordinary `const v = <PureExpr>;`; any other block is left alone. A
    // callback keeps whatever body it has, because the arrow IS the handler.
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
