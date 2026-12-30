// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/frame_expr.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

namespace tessera::compiler::ir {

// State shared by the validator passes. The sets are only used for lookup, never iterated, so
// the order of diagnostics comes from the order of traversal.
struct ValidationContext {
    explicit ValidationContext(const IrModule& module_ref)
        : module(module_ref) {}

    const IrModule& module;
    std::vector<IrDiagnostic> diagnostics;
    std::unordered_set<std::string> component_ids;
    std::unordered_map<std::string, const Component*> components; // id -> record
    std::unordered_map<std::string, const Binding*> bindings;
    std::unordered_set<std::string> used_bindings; // `bind::` ids referenced by some use
    // ADR-126: true while the props of a `Stage3D` node are validated. Only there may an expression
    // read the Stage clock (`stage::clock.<field>`) or call the frame-expression functions.
    bool stage_props = false;
    // Issue #1533: the jump context of the action list being validated (loop depth, inside a
    // `try`, of an async handler/effect). `validate_actions` threads it so a `break` outside a
    // loop, a jump inside a `try`, and any jump in an async body are `TESSERA_IR_MALFORMED`.
    std::size_t jump_loop_depth = 0;
    bool jump_in_try = false;
    bool jump_async = false;
    std::unordered_set<std::string> ui_ids; // project-wide
    std::unordered_set<std::string> component_numeric_ids;
    // Section 2.2: the declared record types by name. A member type and a `record` value resolve
    // against this table; `used_types` records which declared records some declaration or value
    // names, so the warnings pass can report a dead one.
    std::unordered_map<std::string, const RecordType*> types;
    std::unordered_set<std::string> used_types;

    void report(std::string code, std::string message, const SourceSpan& span);
};

// Names visible inside one component.
struct ComponentScope {
    const Component* component = nullptr;
    std::unordered_set<std::string> props; // names
    std::unordered_set<std::string> ids;   // state::, ref::, anim::, env:: ids
    std::unordered_set<std::string> handlers;
    std::unordered_set<std::string> node_ids;
    // The declared IR type of every id a `ref` may name, keyed by the ref base form (`state::x`,
    // `prop::x`, `anim::x`, `env::x`). A dotted ref is member-checked against it (section 4.3).
    std::unordered_map<std::string, std::string> declared_types;
    // Section 3.4: the component declares the `children` prop, so it may place a `Slot`.
    bool declares_children = false;
    // ADR-066 item 4: the `type` literals each `useReducer` state dispatches to, keyed by the
    // state's IR id. A state absent from this map is a plain `useState`, which has no dispatch.
    std::unordered_map<std::string, std::unordered_set<std::string>> dispatch;
    // The `env::` ids of writable environment hooks (`useThemeState`, #1236). Only these accept a
    // `set`: a read-only hook (`useBreakpoint`, `useTheme`) is host-owned and has no setter.
    std::unordered_set<std::string> writable_environment;
};

// A literal string expression's text in `out`; false for any other expression.
inline bool is_literal_string(const Expr& expr, std::string_view& out) {
    const auto* text =
        expr.kind == ExprKind::Literal ? std::get_if<std::string>(&expr.literal) : nullptr;
    if (text == nullptr) {
        return false;
    }
    out = *text;
    return true;
}

// Local names in scope (loop item and index, handler parameters).
using LocalNames = std::vector<std::string>;

// Pure lookups, no diagnostics.
ComponentScope make_scope(const Component& component);
bool reference_resolves(const ComponentScope& scope, const LocalNames& locals, std::string_view id);

// `record_value_allowed` is true in the positions section 4.3 permits (a `useState` initial, a prop
// default, a field of another record value); everywhere else a `record` expression is rejected.
void validate_expr(ValidationContext& context, const ComponentScope& scope,
                   const LocalNames& locals, const Expr* expr, const SourceSpan& where,
                   bool record_value_allowed = false);
// An expression that must exist.
void require_expr(ValidationContext& context, const ComponentScope& scope, const LocalNames& locals,
                  const Expr* expr, const SourceSpan& where, const std::string& what,
                  bool record_value_allowed = false);
// ADR-140 sections 3.1 and 3.2 (#1797): dynamic-component and dynamic-child node fields
// (validate_function_node.cpp).
void validate_node_function_shape(ValidationContext& context, const Node& node);
void validate_node_function_exprs(ValidationContext& context, const ComponentScope& scope,
                                  const LocalNames& locals, const Node& node);
// ADR-140 sections 3.1 and 3.2 (#1797): `lambda`, `invoke`, `componentRef` and `element`
// expression shapes (validate_function_expr.cpp).
void validate_function_expr(ValidationContext& context, const ComponentScope& scope,
                            const LocalNames& locals, const Expr& expr, const SourceSpan& where);
// ADR-104: timer actions belong to an effect (validate_timers.cpp).
void validate_timer_use(ValidationContext& context, const Component& component);
// Issue #1611: one `startTimer` of method `now` (validate_timers.cpp).
void validate_clock_timer(ValidationContext& context, const ComponentScope& scope,
                          const Action& action, const SourceSpan& where);
// Issue #1533: one `break`, `continue` or `return` action (validate_jump.cpp).
void validate_jump(ValidationContext& context, const Action& action, const SourceSpan& where);
// ADR-104 decision 2: `await` actions belong to the top level of an async effect's handler
// (validate_async_effects.cpp).
void validate_async_use(ValidationContext& context, const Component& component);
// Issue #1524: `createTask` and `Await` of `method` `task` shapes (validate_task.cpp).
void validate_await_task(ValidationContext& context, const Action& action, LocalNames& visible,
                         const SourceSpan& where);
void validate_create_task(ValidationContext& context, const ComponentScope& scope,
                          const LocalNames& visible, const Action& action, const SourceSpan& where);

// `Await` of method `fetch` (validate_fetch.cpp); a bound result is appended to `visible`.
void validate_fetch(ValidationContext& context, const ComponentScope& scope, LocalNames& visible,
                    const Action& action, const SourceSpan& where);

// One `join` action: its shape, its awaited children, and the locals it binds (appended to
// `visible`).
void validate_join(ValidationContext& context, const ComponentScope& scope, LocalNames& visible,
                   const Action& action, const SourceSpan& where);

// Animation options and their `onComplete` target (validate_animation.cpp).
void validate_animation_options(ValidationContext& context, const Action& action,
                                const SourceSpan& where);
void validate_on_complete(ValidationContext& context, const ComponentScope& scope,
                          const Action& action, const SourceSpan& where);
void validate_actions(ValidationContext& context, const ComponentScope& scope,
                      const LocalNames& locals, const std::vector<Action>& actions,
                      const SourceSpan& where);
// Issue #1612: one `callContext` action (validate_call_context.cpp).
void validate_call_context(ValidationContext& context, const ComponentScope& scope,
                           const LocalNames& visible, const Action& action,
                           const SourceSpan& where);
// Issue #286, ADR-162: one `callProp` action (validate_call_context.cpp).
void validate_call_prop(ValidationContext& context, const ComponentScope& scope,
                        const LocalNames& visible, const Action& action, const SourceSpan& where);
void validate_type(ValidationContext& context, const std::string& type, const SourceSpan& where);
// Issue #1196: a node event that binds a handler with `captures` must sit in list templates that
// declare each captured loop name (`locals`), else `TESSERA_IR_UNRESOLVED`.
void validate_handler_captures(ValidationContext& context, const ComponentScope& scope,
                               const Node& node, const std::string& event,
                               const std::string& target, const LocalNames& locals);
// The same check, with the record name optionally not marked as used (a member type of a record
// that is itself unused does not make the member's record used).
void validate_type(ValidationContext& context, const std::string& type, const SourceSpan& where,
                   bool mark_used);
void validate_span(ValidationContext& context, const SourceSpan& span, const std::string& what);
// ADR-126: the structural rules of the Stage nodes (validate_stage.cpp). `validate_stage_children`
// runs for every node (a Stage3D has no other parent than a Stage or a Stage3D);
// `validate_stage_node` for a Stage or Stage3D itself.
void validate_stage_children(ValidationContext& context, const Node& node);
void validate_stage_node(ValidationContext& context, const Node& node);
// ADR-135: the structural rules of the FlowFigure nodes (validate_flow_figure.cpp).
// `validate_flow_figure_children` runs for every node (a FlowFigureItem belongs inside its figure);
// `validate_flow_figure_node` for a FlowFigure or FlowFigureItem itself.
void validate_flow_figure_children(ValidationContext& context, const Node& node);
void validate_flow_figure_node(ValidationContext& context, const Node& node);
// ADR-131 (validate_slot.cpp): named and indexed slots. `SlotWalk` is where the walker found a
// `Slot`: its loop depth and visible locals, whether it is the root, and whether it is written
// directly as the slot content of a Component node (a forward into that component's slot).
struct SlotWalk {
    const LocalNames& locals;
    int loop_depth = 0;
    bool is_root = false;
    bool direct_content = false;
};
[[nodiscard]] bool is_named_slot_type(std::string_view type);
void validate_slot_prop(ValidationContext& context, const Prop& prop, const SourceSpan& where);
void validate_slot_node(ValidationContext& context, const ComponentScope& scope, const Node& node,
                        const SlotWalk& walk, std::unordered_set<std::string>& placed);
void validate_slot_content(ValidationContext& context, const Node& node);
// ADR-133: the rules of a `Fragment`, the root of a multi-root component (validate_fragment.cpp).
// Does nothing for any other node.
void validate_fragment_node(ValidationContext& context, const Node& node, bool is_root);
// ADR-081: the structural rules of one `Overlay` node (validate_overlay.cpp).
void validate_overlay_node(ValidationContext& context, const ComponentScope& scope,
                           const Node& node, int loop_depth, bool is_root);
// Issue #1612: validate a `handlerRef` expression against the context handler type spelling it
// supplies. Resolves the declared handler/binding in the component and checks its signature.
void validate_handler_ref(ValidationContext& context, const ComponentScope& scope, const Expr& expr,
                          const std::string& expected_type, const SourceSpan& where);
// ADR-066 item 5 (issue #802): `provider_types` maps a context name to the type its environment
// entries declare, so a provider node's value is validated as a record value when the context is
// record-typed. Empty for the plain walk.
void validate_node_tree(ValidationContext& context, ComponentScope& scope, const Node& root,
                        const std::map<std::string, std::string>& provider_types = {});
// ADR-092 (#1299): the shape of a node's structured `image_sources` -- only an `Image` has one, the
// group and candidate counts are capped, and each file names a `src` and at most one descriptor.
void validate_image_sources(ValidationContext& context, const Node& node);
// Issue #1793: the shape of a node's `media_sources` -- only `Video`/`AudioPlayer` carry one,
// the list is capped and each entry names a non-empty `src`.
void validate_media_sources(ValidationContext& context, const Node& node);
void validate_component(ValidationContext& context, const Component& component);

// ADR-154: the deepest a persisted type may nest (records, lists and nullable wrappers), below the
// JSON decoder's depth cap of 64.
inline constexpr std::size_t kMaxPersistDepth = 32;
// Whether `state`'s type can be stored under its `persist` format (validate_persist.cpp).
void validate_persisted_state(ValidationContext& context, const State& state,
                              const SourceSpan& where);
// ADR-067 item 1 (pending-ui-v1.md sections 3.4 and 4.2): the `resources` entries (service, method,
// key) and the Suspense coverage of the suspending ones. Runs after the node tree so every
// reference a key or a read names is declared.
void validate_resources(ValidationContext& context, const ComponentScope& scope,
                        const Component& component);
// ADR-115 (issue #1525): the `mutations` entries (service, state cells, handlers, invalidated
// resources).
void validate_mutations(ValidationContext& context, const Component& component);

// Module-level record type table checks: ids, names, sorted order, spans, members and cycles
// (sections 2.2 and 11). Must run before any component, so a value and a member type resolve.
void check_type_table(ValidationContext& context);
// Resolves the identifier a structurally valid type names against the type table, reporting
// `TESSERA_IR_UNKNOWN_TYPE` for an undeclared one and (with `mark_used`) marking a declared record
// as named by a component (section 2.2).
void validate_type_names(ValidationContext& context, std::string_view type, const SourceSpan& where,
                         bool mark_used = true);
// A `record` expression (section 4.3): its type, its field set and every field value. `expected` is
// the declared type of the position, or null when the position has none. `scope` and `locals` are
// what a dynamic field value's references resolve against (ADR-066 item 4): a field may read a
// state cell or an action local, so an empty scope would report a valid reference as unresolved.
void validate_record_expr(ValidationContext& context, const ComponentScope& scope,
                          const LocalNames& locals, const Expr& expr, const std::string* expected,
                          const SourceSpan& where);
// ADR-066 item 3: a spread `recordUpdate` expression in a record position. Checks the type/base
// shape, that the base reference resolves, then the fields against `expected` like a record value.
void validate_record_update_expr(ValidationContext& context, const ComponentScope& scope,
                                 const LocalNames& locals, const Expr& expr,
                                 const std::string* expected, const SourceSpan& where);
// Section 4.3: an initial-value position (a `useState` initial or a prop default) of
// `declared_type`. A record-typed position requires a record value of exactly that record; any
// other position runs the ordinary expression rules, which reject a record value there.
void validate_record_position(ValidationContext& context, const ComponentScope& scope,
                              const Expr* expr, const std::string& declared_type,
                              const SourceSpan& where);
// ADR-103: a prop of a Component node whose declared type is a record, a `list<Record>` or an
// `optional<Record>`. A record value (or an array of them) must be of exactly that record; a
// reference or any other pure expression runs the ordinary rules. Returns false, validating
// nothing, when `declared_type` names no declared record: the caller then runs the ordinary
// expression rules, which reject a record value in that position.
[[nodiscard]] bool validate_record_prop_value(ValidationContext& context,
                                              const ComponentScope& scope, const LocalNames& locals,
                                              const Expr& expr, const std::string& declared_type,
                                              const SourceSpan& where);
// The same for the prop `name` of the Component `node`, looking the declared type up in the callee.
// False when the callee or the prop is unknown or the type is no record, so the ordinary prop rules
// (which reject a record value) still apply.
[[nodiscard]] bool validate_component_record_prop(ValidationContext& context,
                                                  const ComponentScope& scope,
                                                  const LocalNames& locals, const Node& node,
                                                  const std::string& name, const Expr& value);
// Section 4.3: a dotted `ref` into a declared record must name a member the record has.
// Issue #1610 (ADR-134): a `listIndex` over a declared list reads a value list (not an element
// list or a map) and its member path names record members.
void validate_list_index_path(ValidationContext& context, const ComponentScope& scope,
                              const Expr& list, std::string_view path, const SourceSpan& where);
void validate_reference_member(ValidationContext& context, const ComponentScope& scope,
                               std::string_view id, const SourceSpan& where);
// Section 2.3 (issue #1102): the zustand-shim stores. Runs after the record table so the state type
// and every set member resolve, and before `close_used_types` so the state record counts as used.
void check_stores(ValidationContext& context);
// Section 9: closes `used_types` over the member types of the records it names, so a record used
// only as a member of another used record counts as used and a record reachable only from an unused
// record stays unused.
void close_used_types(ValidationContext& context);

} // namespace tessera::compiler::ir
