// SPDX-License-Identifier: MIT

#pragma once

#include "codegen_internal.hpp"
#include "emit_dynamic.hpp"
#include "emit_events.hpp"
#include "emit_handler_captures.hpp"

#include <string>
#include <string_view>
#include <vector>

// Issue #1199: a scene-event handler inside a `.map` list template that reads the loop item/index.
// #1196 gave a *callback prop* of a per-item instance this ability (the lambda holds the values and
// is rebound per item). A scene event (`<View key={i} onClick={() => select(i)}>`) has no lambda:
// its adapter is one free function installed by `Node::bind_event` with a `void*` context, and the
// component context cannot tell which item the node belongs to.
//
// The design, per item:
//   * the item record (`Item_<n>`) owns one small adapter object per capturing handler, behind a
//     `unique_ptr` (`HandlerCapture_<template>_<slot>`): a `void* owner`, and one stored value per
//     name in `Handler::captures`. The object's heap address is stable across a keyed reconcile's
//     `std::move` of the record, so the node's installed context never goes stale;
//   * `bind_event` is given that object's address, one per item, so a click on any template node
//     runs the right item's values; the static adapter forwards the captures as the handler's
//     leading parameters, exactly `handler_params` declares them;
//   * every per-item content pass (`apply_item_<n>`) re-reads the stored values from the item's
//     current loop values (guarded, so an unchanged value copies nothing), so a list that shifts
//     under the same keys is seen by the next click.
//
// Nothing is allocated per event: the adapter object is allocated once when the item is built,
// next to the item's nodes, and freed with it.
namespace tessera::compiler::codegen::internal {

// The generated adapter object type of one capture slot of a list template.
[[nodiscard]] std::string item_capture_type(unsigned template_ordinal, unsigned slot);
// The item-record member holding that object (`capture_<slot>`).
[[nodiscard]] std::string item_capture_field(unsigned slot);
// The free adapter function installed with `Node::bind_event`.
[[nodiscard]] std::string item_capture_function(unsigned template_ordinal, unsigned slot);

// True when the list template binds at least one capturing scene event.
[[nodiscard]] bool template_has_item_captures(const ListTemplate& list,
                                              const std::vector<EventAdapter>& adapters);

// Emits the `HandlerCapture_<template>_<slot>` structs (namespace scope, before the item structs so
// `Item_<n>` can own them). Emits nothing when no template binds a capturing scene event, so every
// existing golden stays byte-identical.
void emit_item_capture_structs(CppWriter& writer, const std::vector<EventAdapter>& adapters);

// Collects the adapters of `component` and emits the item structs, giving them their item-scoped
// scene-event adapters when any template binds a capturing scene event (issue #1199). The
// collection runs the same pre-order walk `emit_source` runs, so the two agree on every ordinal.
[[nodiscard]] bool
emit_dynamic_item_structs_with_captures(CppWriter& writer, const ir::Component& component,
                                        const std::vector<const ir::Binding*>& bindings,
                                        const std::vector<ControlledInput>& controlled_inputs,
                                        const DynamicPlan& plan,
                                        const std::vector<ComponentInstance>& instances,
                                        HandlerCaptureTable& capture_table, std::string& error);

// Emits the item-record member of each capture slot of `list` (inside `struct Item_<n>`).
void emit_item_capture_members(CppWriter& writer, const ListTemplate& list,
                               const std::vector<EventAdapter>& adapters);

// The generated adapter functions, in the same anonymous namespace as the other event adapters.
void emit_item_capture_adapters(CppWriter& writer, std::string_view component_name,
                                const std::vector<EventAdapter>& adapters);

// At one template node in `build_item_<n>`: creates the adapter object in the item record, stores
// the current loop values and binds the node. `record` is the item record variable
// (`tessera_out`) and `node_variable` the generated `node_<n>` of the event node (empty when the
// event node is the one `build_item_<n>` returns; such a root is bound by the caller instead).
// Returns false with `error` when a captured name is not a loop local.
[[nodiscard]] bool emit_item_capture_build(CppWriter& writer, unsigned node_ordinal,
                                           std::string_view node_variable, std::string_view record,
                                           const std::vector<EventAdapter>& adapters,
                                           const LocalBindings& locals, std::string& error);

// The per-item refresh at the start of `apply_item_<n>`: guards and updates each stored value from
// the loop, so a moved or changed item is seen by a later click. `record` is the item-record
// expression (`list_<n>_items_[tessera_slot]`).
[[nodiscard]] bool emit_item_capture_apply(CppWriter& writer, const ListTemplate& list,
                                           std::string_view record,
                                           const std::vector<EventAdapter>& adapters,
                                           const LocalBindings& locals, std::string& error);

} // namespace tessera::compiler::codegen::internal
