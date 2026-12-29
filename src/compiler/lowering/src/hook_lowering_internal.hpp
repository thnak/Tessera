// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/hook_manifest.hpp"
#include "tessera/compiler/lowering/component_names.hpp"
#include "tessera/compiler/lowering/hook_lowering.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Internal seam of slice 6: the first-error state shared by the parts of hook lowering. Not
// installed; only src/compiler/lowering includes it.
namespace tessera::compiler::lowering::internal {

// One `Task<T>` local of the async body being lowered (`const task = svc.method(args)`). The
// `Await` of the same name copies the manifest method's return type and idempotence.
struct AsyncTaskLocal {
    std::string name;
    std::string type;
    bool idempotent = false;
};

// An inline arrow written as a behavior callback option. It is lowered after the body pass so its
// `handler::N` follows every declared handler, which `declared_inline_handler_id` relies on.
struct PendingCallback {
    std::size_t behavior = 0; // index into LoweredHooks::behaviors
    std::size_t arg = 0;      // index into that behavior's args
    const jsx::Expr* arrow = nullptr;
    std::vector<ir::Param>
        params; // the arrow's own parameter names with the manifest payload types
};

// An effect whose body lowers to an inline handler (#1228). Lowered after the body pass for the
// same reason as a PendingCallback: its `handler::N` follows every declared handler.
struct PendingEffect {
    std::size_t effect = 0; // index into LoweredHooks::effects
    const jsx::Expr* arrow = nullptr;
    const jsx::Expr* cleanup = nullptr;  // the `return () => ...` arrow (#1235), or null
    const jsx::Expr* on_error = nullptr; // issue #1524: the optional onError callback, or null
};

// A `useMutation` callback (`onSuccess`/`onError`) arrow, lowered after the body pass so its
// `handler::N` follows every declared handler (ADR-115).
struct PendingMutation {
    std::size_t mutation = 0; // index into LoweredHooks::mutations
    const jsx::Expr* on_success = nullptr;
    const jsx::Expr* on_error = nullptr;
};

struct HookState {
    const HookLoweringContext& context;
    std::optional<jsx::Diagnostic> error; // the first error; later reports are ignored
    std::vector<PendingCallback> pending_callbacks{};
    std::vector<PendingEffect> pending_effects{};
    std::vector<PendingMutation> pending_mutations{};
    // Issue #1196: the loop item/index names of the list template the handler is written in. They
    // resolve to themselves, like a handler parameter, so a handler may read them.
    std::vector<std::string> loop_locals{};
    // The typed parameters of the handler being lowered, where the caller knows more than the
    // arrow says (an unannotated `(e) => ...` on an intrinsic takes the event's payload type).
    std::span<const ir::Param> handler_params{};
    // ADR-104: set while the inline effects are lowered, so a timer callback can add its handler
    // (and the timer host requirement) to the component. Null in every other lowering, where a
    // timer is an error.
    LoweredHooks* out = nullptr;
    // The next `timer::<n>` call-site number, and the handles (`const t = setTimeout(...)`) the
    // effect being lowered has stored: name and call-site id.
    unsigned next_timer = 1;
    std::vector<std::pair<std::string, std::string>> timer_handles{};
    // True inside a timer callback, which may not start a timer itself.
    bool in_timer_callback = false;
    // ADR-104 decision 2: true while the body of an async effect is lowered, the only place an
    // `await` is a statement.
    bool in_async_effect = false;
    // Issue #1533: `for...of` bodies being lowered in the current handler. A `break`/`continue`
    // is valid only at depth > 0 (the parser enforces the same rule); the depth also tells the
    // jump lowering whether a `try` boundary or an async body stands between the jump and its
    // loop, which are named rejections there.
    std::size_t loop_depth = 0;
    bool in_async_handler = false;
    // Issue #1610: the states lowered so far, so an index read in a hook knows a state list's
    // element type. Null outside `lower_hooks`.
    const std::vector<ir::State>* states_view = nullptr;
    // Issue #1524: the `Task<T>` locals visible in the async body being lowered, innermost last.
    // Each action list saves and restores its mark so a try body's task stays in its block.
    std::vector<AsyncTaskLocal> task_locals{};
    // ADR-151: set by the first `startViewTransition` lowered in any handler or effect (a declared
    // handler has no `out` to add the requirement to), and turned into the implicit
    // `svc::view_transition_host` service once lowering is done.
    bool uses_view_transition = false;
    jsx::Span view_transition_span{};
};

// ADR-151: declares the implicit `ViewTransitionHost` requirement when a handler or effect started
// a view transition.
void add_view_transition_host(HookState& state, LoweredHooks& out);

// Lowers the arrows queued by `lower_behavior_hook`, filling each behavior arg's handler id.
void lower_pending_callbacks(HookState& state, LoweredHooks& out);
// callback_placeholder.cpp: true when the source writes a callback option declared after `field`,
// and the arg that then holds `field`'s place.
[[nodiscard]] bool writes_later_callback(const jsx::HookEntry& hook, const jsx::HookParam& field,
                                         const jsx::Expr* options);
[[nodiscard]] ir::BehaviorArg absent_callback_arg(const std::string& name);

// Lowers the inline effect bodies queued by `lower_effect_hook`, filling each effect's handler id.
void lower_pending_effects(HookState& state, LoweredHooks& out);

// Reports a TESSERA_IR_* error at `span` unless one was already reported. The diagnostic keeps a
// string_view code, so `code` must point at a string literal.
void fail_hook(HookState& state, std::string_view code, std::string_view message, jsx::Span span,
               std::string_view suggestion = {});

// ADR-140 section 3.3 (#1798): registers an inline handler arrow's parameter names. A plain
// parameter is a local; an object-destructured one becomes a `@pN.field` action-local alias, and
// an array-destructured one is recorded as an ordered pattern read (`indexGet` over `@pN`).
bool bind_handler_parameters(HookState& state, const jsx::Expr& arrow, ComponentNames& names);

// The callee of a call when it is a bare identifier (`useState`), otherwise empty.
std::string callee_name(const jsx::Expr& call);

// IR type of a written type annotation (docs/specs/jsx-subset-v1.md section 5). This is a
// syntactic copy, not the type table of slice 4: `int`, `float`, `string`, `boolean`, `T[]` and
// `T | null` have IR spellings, and any other name is copied verbatim as a record type name
// (docs/specs/ir-v1.md section 2 allows that until the type table lands). Nullopt when the form
// has no IR spelling yet (an inline object, a function type, a generic other than an array).
[[nodiscard]] std::optional<std::string> lower_written_type(const jsx::TypeNode& type);

// ADR-140 section 2 (#1796): a heterogeneous tuple `[T1, T2, ...]` -> `tuple<T1,T2,...>`.
[[nodiscard]] std::optional<std::string> lower_tuple_type(const jsx::TypeNode& type);

// A handler return type annotation; `void` is the empty string (ir-v1.md section 6: absent means
// void), and a null annotation is empty too.
[[nodiscard]] std::optional<std::string> lower_return_type(const jsx::TypePtr& type);

// IR type of a `useState` initial value when `<T>` is omitted: the literal types of
// jsx-subset-v1.md section 5 and nothing else. Nullopt for a `null` literal (no IR null type) or
// any expression that needs the type table.
[[nodiscard]] std::optional<std::string> initial_literal_type(const jsx::Expr& expr);
// The same for a name that is a module constant; nullopt for anything else.
[[nodiscard]] std::optional<std::string> constant_type(const HookLoweringContext& context,
                                                       const jsx::Expr& expr);

// ADR-051 section 1: the written type of a record member, or of a record-valued position. The same
// mapping as `lower_written_type`; it exists as its own name so the record table's "a member is a
// value" rule has one place to reject a `children`/callback member.
[[nodiscard]] std::optional<std::string> lower_written_value_type(const jsx::TypeNode& type);

// Lowers one component expression with the component's names, or null with the first error
// recorded in `state`.
// ADR-111 item 4: a map-typed `useState` initial object (map_lowering.cpp).
[[nodiscard]] ir::ExprPtr lower_map_initial(HookState& state, const jsx::Expr& object,
                                            const NameResolver& names);
[[nodiscard]] ir::ExprPtr lower_component_expression(HookState& state, const jsx::Expr& expr,
                                                     const NameResolver& names);
// Issue #1618: a `list<Record>` `useState` initial lowered from an object array, or from a
// `.map(...)` whose arrow returns an object literal. Nullopt when the initial is neither (the
// ordinary expression path handles list references and other list expressions).
[[nodiscard]] std::optional<ir::ExprPtr> lower_record_list_initial(HookState& state,
                                                                   const ir::RecordType& element,
                                                                   const jsx::Expr& initial,
                                                                   const ComponentNames& names);
// Issue #1618: a `list<Record>` setter value lowered from an array literal of object literals and
// spread list parts (`[...tokens.slice(0, i), {...}, ...]`). Nullopt when the value is not an
// array.
[[nodiscard]] std::optional<ir::ExprPtr> lower_record_list_setter(HookState& state,
                                                                  const ir::RecordType& element,
                                                                  const jsx::Expr& value,
                                                                  const NameResolver& names);
// Issue #1533/#1618: a record-typed or `list<Record>`-typed state's setter value: a record
// object literal (possibly through a `const` local), a spread update, or a `list<Record>` array
// literal of record values. Nullopt when the setter uses the ordinary expression path.
[[nodiscard]] std::optional<ir::ExprPtr> lower_record_state_setter(HookState& state,
                                                                   const std::string& type,
                                                                   const jsx::Expr& value,
                                                                   const NameResolver& names);

// The actions of a setter-call arrow (jsx-subset-v1.md section 9.2). An empty arrow is an empty
// list; a statement that is not a setter call or an animated-value `.set(...)` is an error.
[[nodiscard]] std::vector<ir::Action> lower_actions(HookState& state, const jsx::Expr& arrow);

// The preview body of a native handler (jsx-subset-v1.md section 9.3): setter calls and animated
// `.set(...)` calls as actions, plus an optional final `return <PureExpr>;`. Nullopt when the body
// is empty or is outside those rules; the front end does not yet diagnose such a body, so the
// designer has nothing to run for it, and no error is recorded in `state`.
[[nodiscard]] std::optional<ir::Preview> lower_preview(HookState& state, const jsx::Expr& arrow);

// The parameters of a declared handler from its annotations. A parameter without a written type
// is an error: event payload types need the type table of slice 4.
[[nodiscard]] std::vector<ir::Param> lower_handler_params(HookState& state, const jsx::Expr& arrow);

// One hook or binding of a component, in source order. `lower_hooks` calls these from its single
// body pass; each reports at most one error in `state`.
void lower_effect_hook(HookState& state, std::size_t index, LoweredHooks& out);

// One behavior hook call (ADR-064 item 7): the analyzer already checked the form against the
// manifest, so this turns the recorded call into an IR behaviors entry. `names` resolves the option
// expressions, which may read props, state and earlier hooks.
void lower_behavior_hook(HookState& state, std::size_t index, LoweredHooks& out,
                         const NameResolver& names);
// One `environment` hook call (docs/specs/jsx-subset-v1.md section 7.1): the analyzer already
// checked the form, so this turns the recorded call into an IR `environment[]` entry.
void lower_environment_hook(HookState& state, std::size_t index, LoweredHooks& out,
                            const NameResolver& names);
// ADR-066 item 5 (issue #802): one `useContext(Ctx)` call, lowered to an environment entry whose
// provider is `context:<Ctx>` and whose argument is the context's default value.
void lower_context_use(HookState& state, std::size_t index, LoweredHooks& out,
                       const NameResolver& names);
// ADR-050 section 3.1 (issue #177): one `useService<T>()` statement, lowered to an IR `services[]`
// entry. The analyzer resolved `T` against the manifest, so the entry takes its C++ type and
// header.
void lower_service_hook(HookState& state, std::size_t index, LoweredHooks& out);
// ADR-067 item 1 (issue #656): one `useResource(service.method, key, options)` call, lowered to an
// IR `resources[]` entry. The analyzer resolved the service binding and the method.
void lower_resource_hook(HookState& state, std::size_t index, LoweredHooks& out,
                         const NameResolver& names);
// ADR-050 open question 6: one `useObservable(svc.member)` statement, lowered to an IR
// `observables[]` entry. The analyzer resolved the service binding, the member and its type.
void lower_observable_hook(HookState& state, std::size_t index, LoweredHooks& out);
// ADR-067 item 5 (issue #656): one `useDeferredValue(x)` call, lowered to a `deferred_value`
// behavior whose one arg is the state it defers and whose output has that state's scalar type.
void lower_deferred_value_hook(HookState& state, std::size_t index, LoweredHooks& out,
                               const NameResolver& names);
void lower_declared_arrow_hook(HookState& state, std::size_t index, LoweredHooks& out);
// ADR-115 (issue #1525): one `useMutation(service.method, options)` call, lowered to an IR
// `mutations[]` entry plus its pending/failed/error state cells; the callbacks are queued and
// lowered by `lower_pending_mutations` after the body pass.
void lower_mutation_hook(HookState& state, std::size_t index, LoweredHooks& out);
void lower_pending_mutations(HookState& state, LoweredHooks& out);

// One `const [state, dispatch] = useReducer(reduce, initial)` in its accepted form (ADR-066 item
// 4): the state cell plus one handler per case. `rules/reducer.cpp` has already resolved the shape,
// so this reads the recorded `ReducerInfo` and emits it.
void lower_reducer_hook(HookState& state, std::size_t index, LoweredHooks& out,
                        const NameResolver& names);

} // namespace tessera::compiler::lowering::internal
