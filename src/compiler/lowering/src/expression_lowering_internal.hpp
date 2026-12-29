// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/lowering/expression_lowering.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Internal seam between the expression lowerer and its parts (literal, reference, call,
// template). Not installed: only src/compiler/lowering includes it.
namespace tessera::compiler::lowering::internal {

struct NodeState;

struct LoweringState {
    const ExpressionLoweringContext& context;
    std::optional<jsx::Diagnostic> error; // the first error; later calls are ignored
    // Decision 8: the initializers currently being inlined, outermost first. A local that reaches
    // itself (`const a = a;`, or a longer cycle) is reported instead of recursing forever.
    std::vector<const jsx::Expr*> inlining;
    // ADR-066 item 3: the names a nested expression scope binds, such as a `filter` predicate's
    // item. `resolve_name` consults this before the resolver, so the name resolves to itself (an
    // action local, as a handler parameter does) and cannot leak past the scope it was pushed for.
    std::vector<std::string> scope;
    // ADR-140 section 3.3 (#1798): locals bound by a destructured function parameter, each read
    // as a chain of `indexGet` calls over the hidden lambda parameter that carries the value.
    struct PatternReference {
        std::string name;
        std::string param;
        std::vector<jsx::PatternStep> path;
    };
    std::vector<PatternReference> patterns;
    // ADR-140 section 3.1 (#1797): the name resolver active inside a function value body (the
    // component resolver extended with the body's block consts, or a helper-only resolver).
    const NameResolver* active_names = nullptr;
    // ADR-140 section 3.1 (#1797): module helpers currently being lowered, so a self-call becomes
    // a reference to the enclosing lambda's own name instead of inlining forever.
    std::vector<std::string> function_stack;
    // ADR-140 section 3.1/3.2 (#1797): the node-lowering state when this expression is inside a
    // component (the context's opaque pointer), so a function body's JSX can use the node rules.
    NodeState* node_state = nullptr;
};

// The resolver an expression uses: the active function-body resolver when set, else the context.
[[nodiscard]] inline const NameResolver* resolver_of(const LoweringState& state) {
    return state.active_names != nullptr ? state.active_names : state.context.names;
}

// ADR-140 section 3.1 (#1797): an Arrow AST value lowered to an IR `Lambda` expression
// (function_lowering.cpp).
[[nodiscard]] ir::ExprPtr lower_function_value(LoweringState& state, const jsx::Expr& arrow);
// ADR-140 section 3.1 (#1797): a module helper lowered to an IR `Lambda` expression.
[[nodiscard]] ir::ExprPtr lower_helper_function(LoweringState& state,
                                                const FunctionBinding& function);
// ADR-140 section 3.1 (#1797): lower a function's statement block (const locals and a final
// `return`) with the parameters bound; null after reporting. `outer` is the resolver of the
// scope the function was written in, or null for a module helper.
[[nodiscard]] ir::ExprPtr lower_function_body(LoweringState& state, const jsx::Expr* body,
                                              std::string_view owner, const NameResolver* outer);
// ADR-140 section 3.1/3.2 (#1797): a JSX element or fragment as a first-class value, lowered
// through the node rules into an IR `element` expression (jsx_expression_lowering.cpp).
[[nodiscard]] ir::ExprPtr lower_jsx_expression(LoweringState& state, const jsx::Expr& expr);

[[nodiscard]] ir::ExprPtr lower_expr(LoweringState& state, const jsx::Expr& expr);
// ADR-128 (helper_boundary.cpp): converts or rejects an inlined helper value.
[[nodiscard]] ir::ExprPtr cross_helper_boundary(LoweringState& state, ir::ExprPtr value,
                                                const jsx::HelperBoundary& boundary,
                                                jsx::Span span);
[[nodiscard]] ir::ExprPtr lower_literal(LoweringState& state, const jsx::Expr& expr);
[[nodiscard]] ir::ExprPtr lower_reference(LoweringState& state, const jsx::Expr& expr);
// The dotted source chain of an identifier/member expression (`a.b.c`), or empty when the
// expression is not one (reference_lowering.cpp). Call lowering classifies a method receiver
// through it, so a receiver is read exactly as reference lowering resolves it.
[[nodiscard]] std::string reference_chain(const jsx::Expr& expr);
[[nodiscard]] ir::ExprPtr lower_template(LoweringState& state, const jsx::Expr& expr);
[[nodiscard]] ir::ExprPtr lower_call(LoweringState& state, const jsx::Expr& expr);
// ADR-140 section 3.3 (#1798): interpreted-tier standard-library calls and object literals
// (stdlib_lowering.cpp). Nullopt when the call is not a standard-library form.
[[nodiscard]] std::optional<ir::ExprPtr>
lower_stdlib_call(LoweringState& state, const jsx::Expr& expr, const jsx::Expr& callee);
[[nodiscard]] ir::ExprPtr lower_stdlib_object(LoweringState& state, const jsx::Expr& object);

// ADR-140 section 3.1 (#1797): a call through a function value lowered to `invoke`
// (call_function_lowering.cpp, split out of call_lowering.cpp at the size limit).
[[nodiscard]] ir::ExprPtr lower_function_invoke(LoweringState& state, const jsx::Expr& call,
                                                const jsx::Expr& callee);
// ADR-140 section 2 (#1796): a user type guard call or `Array.isArray(value)`, the dynamic calls
// of the interpreted tier. Nullopt when `callee` is neither, so the ordinary call rules apply; an
// engaged null result means an error was recorded in `state`.
[[nodiscard]] std::optional<ir::ExprPtr>
lower_dynamic_call(LoweringState& state, const jsx::Expr& expr, const jsx::Expr& callee);

// ADR-066 item 3 / issue #1625: the receiver-taking pure methods and the `tesseraMessage` form
// (method_lowering.cpp, split out of call_lowering.cpp at the size limit).
[[nodiscard]] ir::ExprPtr lower_filter(LoweringState& state, const jsx::Expr& call,
                                       const jsx::Expr& receiver);
// Issue #1533: the value forms of `.map` and `.reduce` (method_lowering.cpp).
[[nodiscard]] ir::ExprPtr lower_map(LoweringState& state, const jsx::Expr& call,
                                    const jsx::Expr& receiver);
[[nodiscard]] ir::ExprPtr lower_reduce(LoweringState& state, const jsx::Expr& call,
                                       const jsx::Expr& receiver);
// Issue #1884: `list.findIndex(item => <bool>)` / `(item, index)` -> `listFindIndex`.
[[nodiscard]] ir::ExprPtr lower_find_index(LoweringState& state, const jsx::Expr& call,
                                           const jsx::Expr& receiver);
[[nodiscard]] ir::ExprPtr lower_list_slice(LoweringState& state, const jsx::Expr& call,
                                           const jsx::Expr& receiver);
[[nodiscard]] ir::ExprPtr lower_list_slice_from(LoweringState& state, const jsx::Expr& call,
                                                ir::ExprPtr list);
[[nodiscard]] ir::ExprPtr lower_sort(LoweringState& state, const jsx::Expr& call,
                                     const jsx::Expr& receiver, bool key_only);
[[nodiscard]] ir::ExprPtr lower_then_by(LoweringState& state, const jsx::Expr& call,
                                        const jsx::Expr& receiver);
[[nodiscard]] ir::ExprPtr lower_string_method(LoweringState& state, const jsx::Expr& call,
                                              const jsx::Expr& receiver);
[[nodiscard]] ir::ExprPtr lower_string_slice_from(LoweringState& state, const jsx::Expr& call,
                                                  ir::ExprPtr base);
[[nodiscard]] ir::ExprPtr lower_message(LoweringState& state, const jsx::Expr& call);

// ADR-111 item 4: `Record<string, T>` / `Map` forms (map_lowering.cpp).
[[nodiscard]] bool is_map_object(const jsx::Expr& object);
[[nodiscard]] ir::ExprPtr lower_map_object(LoweringState& state, const jsx::Expr& object);
[[nodiscard]] bool is_map_builder(const jsx::Expr& expr);
[[nodiscard]] ir::ExprPtr lower_map_builder(LoweringState& state, const jsx::Expr& call);
[[nodiscard]] ir::ExprPtr lower_map_get(LoweringState& state, const jsx::Expr& call,
                                        const jsx::Expr& receiver);
[[nodiscard]] ir::ExprPtr lower_object_keys(LoweringState& state, const jsx::Expr& call);
[[nodiscard]] ir::ExprPtr lower_object_values(LoweringState& state, const jsx::Expr& call);
// ADR-111 item 4: `new Set()` is the empty list and `new Set(list)` keeps the first of each equal
// member (iteration_lowering.cpp).
[[nodiscard]] ir::ExprPtr lower_new_set(LoweringState& state, const jsx::Expr& call);
// Issue #1533: the map and set iteration methods (iteration_lowering.cpp). Nullopt when `call` is
// none of them.
[[nodiscard]] std::optional<ir::ExprPtr>
lower_iteration_call(LoweringState& state, const jsx::Expr& call, const jsx::Expr& callee);
// Issue #1533: a map-typed loop reference (`for (const k of m)`) becomes `mapKeys(m)`.
[[nodiscard]] ir::ExprPtr wrap_map_loop_source(const jsx::Expr& source_expr, ir::ExprPtr source,
                                               const NameResolver& names);

// Issue #1610 (ADR-134): `list[i]` and the member chains over it (index_lowering.cpp). The base
// returns the `[]` node under `expr` (`a[i].b?.c` gives `a[i]` and the path `b.c`), or null when
// `expr` is not an index read. `fallback` is the right side of `list[i] ?? d`, or null.
[[nodiscard]] const jsx::Expr* index_read_base(const jsx::Expr& expr, std::string& path);
[[nodiscard]] ir::ExprPtr lower_index_read(LoweringState& state, const jsx::Expr& expr,
                                           const jsx::Expr* fallback);
// The declared IR type of a lowered expression, as far as the lowering can tell without a type
// pass (index_lowering.cpp): a prop/state ref (and a member path into it), a list operation's
// list, an index read's element, or a literal. Empty when unknown. Call lowering reads it for a
// `slice` receiver whose source shape names no kind.
[[nodiscard]] std::string static_type(const ExpressionLoweringContext& context,
                                      const ir::Expr& expr);

// Numeric literal typing (jsx-subset-v1.md section 5, "Literal types"; ir-v1.md section 4.1).
// Shared by literal lowering and the single minimum-int fold of the unary minus.
[[nodiscard]] bool has_fraction_or_exponent(std::string_view spelling);
[[nodiscard]] std::optional<std::int64_t> int32_value(double number);

// Reports a TESSERA_IR_* error at `span` unless one was already reported. The diagnostic keeps a
// string_view code, so `code` must point at a string literal.
void fail(LoweringState& state, std::string_view code, std::string message, jsx::Span span,
          std::string suggestion = {});

} // namespace tessera::compiler::lowering::internal
