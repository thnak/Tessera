// SPDX-License-Identifier: MIT

#pragma once

#include "codegen_internal.hpp"
#include "emit_dirty.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Component prop and callback-prop instantiation (docs/design/compiler.md section 11,
// docs/specs/component-model-v1.md section 3). A `Component` node passes its props to the
// referenced component's declared prop records: a value prop assigns the generated member of the
// instance before it is built, and a record-typed (callback) prop is bound through the node's
// events. No library component gets a special path; `Field` is an ordinary declared component.
namespace tessera::compiler::codegen::internal {

// True for an IR type with a plain generated C++ value form (a primitive, `list<T>`, `optional<T>`,
// or a declared record of `records`). False for a record name that is not declared: a record-typed
// prop is then a callback prop, which is not a value and must be bound through `node.events`
// (docs/specs/component-model-v1.md section 3).
[[nodiscard]] bool is_value_prop_type(std::string_view ir_type,
                                      std::span<const ir::RecordType> records = {});

// The generated C++ type of a callback prop: `std::function<void(const <Record>&)>` for a prop
// whose IR type names a scene payload record, and `std::function<void()>` for the payload-free
// `callback` prop of a library component (`Form`'s `validate`/`onSubmit`). Empty when the type has
// no C++ mapping.
[[nodiscard]] std::string callback_prop_type(std::string_view ir_type);

// How `apply_props()` guards one prop assignment: a 64-bit FNV-1a value hash for a printable scalar
// or list-of-printable prop (the same allocation-free change detection apply_state() uses), a
// one-shot bound flag for a callback (the lambda is built once), or no guard when the type has no
// hashable form. A record value is `None`: ADR-051 section 5 does not generate equality or hashing
// for a record in this slice, so a record prop is assigned on every refresh (as a list would be).
enum class PropGuard : std::uint8_t { None, Value, Callback };

[[nodiscard]] PropGuard prop_guard(std::string_view ir_type,
                                   std::span<const ir::RecordType> records = {});

// ADR-103: true when `ir_type` is a declared record, or a `list<>`/`optional<>` of one. Such a prop
// is written once when its value is constant and compared with `==` (the generated defaulted
// equality) when it is not.
[[nodiscard]] bool is_record_valued_prop(std::string_view ir_type,
                                         std::span<const ir::RecordType> records);

// The caller-struct member that guards one instance prop: apply_props() guards every assignment, a
// value prop stores its last FNV-1a hash, a callback prop a one-shot bound flag, and a
// record-valued prop (ADR-103) a bound flag for its constant form (docs/design/compiler.md section
// 11).
void emit_prop_guard_member(CppWriter& writer, const ComponentInstance& instance,
                            const PropBinding& binding, std::span<const ir::RecordType> records);

// Writes one record-valued instance prop (ADR-103): once when the value is constant, else compared
// with `==` and moved in only on a change, marking every leaf dirty bit and scheduling the child.
// `value_text` is the C++ initializer of the value. `first_build` is the lazy branch's first push,
// which writes unconditionally and does not schedule.
void emit_record_instance_prop(CppWriter& writer, std::span<const ir::RecordType> records,
                               const ComponentInstance& instance, const PropBinding& binding,
                               const std::string& value_text, bool first_build);

// True when `expr` reads no cell, prop or loop name: a literal, or a record or array of them.
[[nodiscard]] bool expr_is_constant(const ir::Expr& expr);

// The generated caller-struct member that stores a prop's guard. `_hash_` is a `std::uint64_t`,
// `_bound_` is a `bool`.
[[nodiscard]] std::string prop_guard_member(unsigned ordinal, std::string_view name);
[[nodiscard]] std::string prop_bound_member(unsigned ordinal, std::string_view name);

// Resolves and validates the props and callback props of one instance against the target
// component's declared prop records. Unknown prop names, a value passed for a callback prop (or a
// callback bound for a value prop), a literal of the wrong type, and an unbound/undeclared handler
// are codegen errors. The result is deterministic: declared prop order first, then events order.
[[nodiscard]] bool collect_instance_props(const ir::IrModule& module, const ir::Component& owner,
                                          const ir::Node& node, const ir::Component& target,
                                          ComponentInstance& instance, std::string& error);

// Emits `<Name>::apply_props()`: one assignment per value prop and one lambda per callback prop for
// every component instance the component owns, in instance order. Returns false with `error` when a
// prop value has no C++ form. Nothing is emitted when no instance has prop bindings.
// The lambda that adapts a bound callback prop of a child instance to the caller's handler: no
// payload, a scalar (#1069) or a payload record. False with `error` set for a payload with no C++
// record.
[[nodiscard]] bool emit_callback_lambda(CppWriter& writer, const std::string& member,
                                        const PropBinding& binding, std::string& error,
                                        const std::vector<std::string>& capture_values = {});

[[nodiscard]] bool emit_apply_props(CppWriter& writer, const ir::Component& owner,
                                    std::span<const ir::RecordType> records, const DirtyPlan& dirty,
                                    const std::vector<ComponentInstance>& instances,
                                    std::string& error);

// ADR-066 item 5 (issue #802): the same walk, plus the provider push — for every instance whose
// component consumes a context this component provides, `apply_props()` pushes the provider's
// value into that instance's consumer setter. `module` resolves the instance's component to its
// `context:` environment entries.
[[nodiscard]] bool emit_apply_props_with_context(CppWriter& writer, const ir::Component& owner,
                                                 const ir::IrModule& module,
                                                 std::span<const ir::RecordType> records,
                                                 const DirtyPlan& dirty,
                                                 const std::vector<ComponentInstance>& instances,
                                                 std::string& error);

// ADR-066 item 5 (issue #802): the provider nodes of one component's tree, by context name
// (`emit_provider_push.cpp`). False when the component provides no context.
[[nodiscard]] bool collect_providers(const ir::Component& owner,
                                     std::map<std::string, const ir::Node*>& out);

// A provider that wraps the component's own `{children}` slot (issue #1170): the context's name,
// the provider node, the C++ type of its value and whether that is a record.
struct SlotContext {
    std::string context;
    const ir::Node* provider = nullptr;
    std::string cpp_type;
    bool record = false;
};

// The slot-wrapping providers of `owner` whose context some component in `module` consumes (that
// consumer names the value's C++ type).
[[nodiscard]] std::vector<SlotContext> slot_contexts(const ir::Component& owner,
                                                     const ir::IrModule& module);

// The prop assignments of one instance (see emit_props.cpp); `first_build` is a lazy branch's
// first push, which skips the dirty gates and the child's schedule.
[[nodiscard]] bool emit_instance_props(CppWriter& writer, const ir::Component& owner,
                                       std::span<const ir::RecordType> records,
                                       const DirtyPlan& dirty, const ComponentInstance& instance,
                                       bool first_build, std::string& error);

// True when `apply_props()` has anything to do: an instance prop or a provider.
[[nodiscard]] bool needs_apply_props(const ir::Component& owner,
                                     const std::vector<ComponentInstance>& instances,
                                     const ir::IrModule& module);

// One context an intermediate component forwards to a consumer below its instances (issue
// #1187 item 2): the context's name and the C++ type of its value. The component exposes a
// `set_forwarded_<Ctx>` setter and keeps its own sink list for the consumers below.
struct ForwardedContext {
    std::string context;
    std::string cpp_type;
};

// Provider side: the sink registry declaration, its `on_slot_context_<Ctx>` definition and the
// per-update delivery to the registered sinks (emitted inside `apply_props()`).
void emit_slot_context_declarations(CppWriter& writer, const std::vector<SlotContext>& contexts,
                                    const std::vector<ForwardedContext>& forwarded);
[[nodiscard]] bool emit_slot_context_definitions(CppWriter& writer, const ir::Component& owner,
                                                 const ir::IrModule& module,
                                                 const std::vector<SlotContext>& contexts,
                                                 std::string& error);
void emit_slot_context_pushes(CppWriter& writer, const ir::Component& owner,
                              const ir::IrModule& module, const std::vector<SlotContext>& contexts,
                              std::string& error);
[[nodiscard]] bool
emit_forwarded_context_definitions(CppWriter& writer, const ir::Component& owner,
                                   const std::vector<ForwardedContext>& forwarded);
void emit_forwarded_context_pushes(CppWriter& writer, const ir::Component& owner,
                                   const ir::IrModule& module,
                                   const std::vector<ComponentInstance>& instances,
                                   const std::vector<ForwardedContext>& forwarded);
// True when an instance of the component named by `component_id` carries an unshadowed consumer
// of `context` — itself or below it — so a value pushed into the instance must be re-delivered
// onwards (issue #1187 item 2; defined in emit_provider_push.cpp).
[[nodiscard]] bool instance_transits(const ir::IrModule& module, const std::string& component_id,
                                     const std::string& context);
// True when `component` exposes `set_forwarded_<context>` — it forwards the context instead of
// consuming it itself (issue #1187 item 2).
[[nodiscard]] bool component_forwards(const ir::IrModule& module, const ir::Component& component,
                                      const std::string& context);
// The forwarded declaration lines for one `forwarded_contexts` result (emit_forwarded_context.cpp).
void emit_forwarded_declarations(CppWriter& writer, const std::vector<ForwardedContext>& forwarded);
// The contexts `owner` forwards to consumers below its instances (issue #1187 item 2).
[[nodiscard]] std::vector<ForwardedContext>
forwarded_contexts(const ir::Component& owner, const ir::IrModule& module,
                   const std::vector<ComponentInstance>& instances);

// Caller side: after `build()` of the instance `ordinal` of `target`, one sink per slot context
// that sets the consumers inside `instance_node`'s slot content. True when anything was emitted.
bool emit_forward_hookup(CppWriter& writer, const ir::IrModule& module, unsigned ordinal,
                         const ir::Component& target, const ir::Component& owner,
                         const std::vector<ComponentInstance>& owner_instances);
bool emit_slot_context_hookup(CppWriter& writer, const ir::IrModule& module,
                              const ir::Node& instance_node, unsigned ordinal,
                              const ir::Component& target);

// The provider half of `apply_props()`: one push per instance under a provider of a context it
// consumes, into the instance's consumer setter. Emits nothing when the component provides no
// context.
[[nodiscard]] bool emit_provider_pushes(CppWriter& writer, const ir::Component& owner,
                                        const ir::IrModule& module,
                                        const std::map<std::string, const ir::Node*>& provided,
                                        const std::vector<ComponentInstance>& instances,
                                        std::string& error);

// One per-item instance's props (docs/design/compiler-node-state.md section 3). `record` names the
// item record (`tessera_out`) and `field` the instance field in it (`tessera_out.child_7`).
// `initial` emits the values the instance is built with (no guard; a callback lambda is bound once
// and captures `this`, the item's owner component); otherwise it emits the hash-guarded refresh the
// per-item content pass runs. A prop value may read the loop locals (`locals`).
[[nodiscard]] bool emit_item_instance_props(CppWriter& writer, const ir::Component& owner,
                                            const ComponentInstance& instance,
                                            std::string_view record, std::string_view field,
                                            const LocalBindings& locals, bool initial,
                                            std::string& error,
                                            std::span<const ir::RecordType> records = {});

// The value members of a generated component struct: props, state cells, refs and animated values
// (`emit_header_members.cpp`). False with `error` set when a type has no C++ form.
[[nodiscard]] bool emit_value_members(CppWriter& writer, const ir::Component& component,
                                      const ir::IrModule& module, std::string& error);

} // namespace tessera::compiler::codegen::internal
