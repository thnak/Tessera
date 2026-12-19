// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "elements/emit_custom_elements.hpp"
#include "events/emit_controlled.hpp"
#include "events/emit_events.hpp"
#include "events/emit_handler_captures.hpp"
#include "plan/emit_dynamic.hpp"

#include <span>
#include <string>
#include <vector>
namespace tessera::compiler::codegen::internal {

// Collects the adapters of `component` and emits the item structs, giving them their item-scoped
// scene-event adapters when any template binds a capturing scene event (issue #1199). The
// collection runs the same pre-order walk `emit_source` runs, so the two agree on every ordinal.
[[nodiscard]] bool emit_dynamic_item_structs_with_captures(
    CppWriter& writer, const ir::Component& component,
    const std::vector<const ir::Binding*>& bindings,
    const std::vector<ControlledInput>& controlled_inputs, const DynamicPlan& plan,
    const std::vector<ComponentInstance>& instances, HandlerCaptureTable& capture_table,
    std::string& error, std::span<const ir::RecordType> records = {},
    std::span<const CustomElementSite> custom_elements = {});

void emit_dynamic_item_structs(CppWriter& writer, const DynamicPlan& plan,
                               const std::vector<ComponentInstance>& instances,
                               const std::vector<EventAdapter>* adapters = nullptr,
                               std::span<const CustomElementSite> custom_elements = {});

void emit_dynamic_fields(CppWriter& writer, const DynamicPlan& plan);

void emit_dynamic_declarations(CppWriter& writer, const DynamicPlan& plan);

// True when a loop source is a derived list (`listFilter`/`listSlice`, not a plain `Ref`), so
// `apply_list_<n>()` materializes it into a cached component member instead of reading a ref.
[[nodiscard]] bool source_needs_cache(const ir::Expr& source);

// The cached member holding a derived loop source (`list_<n>_src_`), and its "has a value yet"
// flag (`list_<n>_src_set_`). Both are empty for a plain `Ref` source, which reads in place.
[[nodiscard]] std::string derived_source_member(unsigned ordinal);

[[nodiscard]] std::string derived_source_set_member(unsigned ordinal);

} // namespace tessera::compiler::codegen::internal
