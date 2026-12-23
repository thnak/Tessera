// SPDX-License-Identifier: MIT

#pragma once

#include "plan/emit_dynamic.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// IR -> generated C++ for VirtualList/VirtualGrid item templates (ir-v1.md section 3.5,
// virtualization-v1.md section 10):
//
// - the collection node is an ordinary fixed container node; the item template is not a child, so
//   the bounded realized window is attached to it by apply_virtual_<n>();
// - the window math (prefix sums, estimates, scroll anchoring) belongs to the runtime
//   (`tessera::ui::virtualization::ItemGeometry`), so the generated method takes the half-open
//   [first, last) range the host computed and never re-implements geometry;
// - the item table, keyed reuse, NodeId slots and the per-item content hash reuse the keyed-list
//   emission shape (emit_list.cpp), sized to the applied window (no fixed cap).
namespace tessera::compiler::codegen::internal {

struct EventAdapter; // emit_events.hpp

// Resolves and validates the collection-level events of every virtual collection in the plan:
// `onScroll` maps to a handler/binding taking the scene `ScrollEvent` payload (or no parameter at
// all) and `onEndReached` to one taking no payload. Invalid forms are TESSERA_CODEGEN_UNSUPPORTED.
// Called once after the dynamic plan is collected; fills `ListTemplate::events`.
[[nodiscard]] bool collect_virtual_events(const ir::Component& component,
                                          const std::vector<const ir::Binding*>& bindings,
                                          DynamicPlan& plan, std::string& error);

// Emits `<Name>::apply_virtual_<n>(first, last)`: detaches the current window, reconciles it by key
// against the bounded table, attaches item nodes with absolute-index NodeId slots, then runs the
// hash-compared per-item content pass.
[[nodiscard]] bool emit_apply_virtual(CppWriter& writer, const ir::Component& component,
                                      std::span<const ir::RecordType> records,
                                      const ListTemplate& collection,
                                      const std::vector<ComponentInstance>& instances,
                                      const std::vector<EventAdapter>& adapters,
                                      std::span<const CustomElementSite> custom_elements,
                                      std::string& error);

// Emits `<Name>::sync_virtual_lists()` for a component with virtual collections: the host's
// post-layout hook (UpdateTicket::sync). It reads each collection's scroll offset and viewport from
// the scene node, calls `scroll_virtual_<n>` only when the offset, the viewport or the component's
// data changed since the last pass, writes a re-anchored offset back, and returns true while a
// realized window changed so the host lays the new rows out (issue #1218). Emits nothing for a
// plan without virtual collections.
void emit_virtual_sync(CppWriter& writer, const ir::Component& component, const DynamicPlan& plan);

// Emits `<Name>::scroll_virtual_<n>(scroll_offset, viewport_extent)`: the generated scroll entry
// point. It syncs the geometry count, runs the re-seed path (a geometry prop/state change
// re-anchors the offset in place), refines the prefix sums from the realized items' measured
// main-axis bounds, re-anchors again with the section 6 rule, applies the overscanned realized
// window, then dispatches `onScroll` and the edge-triggered, distance-throttled `onEndReached`.
[[nodiscard]] bool emit_virtual_scroll(CppWriter& writer, const ir::Component& component,
                                       std::span<const ir::RecordType> records,
                                       const ListTemplate& collection, std::string& error);

} // namespace tessera::compiler::codegen::internal
