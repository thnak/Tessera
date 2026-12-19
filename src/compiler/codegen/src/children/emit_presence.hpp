// SPDX-License-Identifier: MIT

#pragma once

#include "plan/emit_dynamic.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {

// ADR-139: emits the branch transition statements for one presence-controlled conditional slot.
// `branch_prefix` is `branch_` (component members) or `tessera_out.branch_` (item fields);
// `field_suffix` is `_` on the component and empty on an item record.
void emit_presence_branch_transition(CppWriter& writer, const DynamicPlan& plan,
                                     const DynamicChild& child, std::string_view branch_prefix,
                                     std::string_view field_suffix, std::string_view show,
                                     std::string_view exit_seq);

// Emits the presence vocabulary include only for a component whose plan has presence.
void emit_presence_header_include(CppWriter& writer, const DynamicPlan& plan);

// ADR-139 list helpers shared between the reconcile and the presence tick.
void emit_presence_item_freeze(CppWriter& writer, const ListTemplate& list,
                               const std::vector<ComponentInstance>& instances,
                               const std::string& item);
void emit_presence_item_unfreeze(CppWriter& writer, const ListTemplate& list,
                                 const std::vector<ComponentInstance>& instances,
                                 const std::string& item);
void emit_presence_item_cleanup(CppWriter& writer, const ListTemplate& list,
                                const std::vector<ComponentInstance>& instances,
                                const std::string& item,
                                std::span<const CustomElementSite> custom_elements = {});

// Emits `apply_list_<n>` for a presence-controlled keyed list (exiting row table, reversal and
// stable row content). `emit_list.cpp` calls this instead of the destroy-on-remove reconcile.
[[nodiscard]] bool emit_presence_list_apply(CppWriter& writer, const ir::Component& component,
                                            std::span<const ir::RecordType> records,
                                            const DynamicPlan& plan, const ListTemplate& list,
                                            const std::vector<ComponentInstance>& instances,
                                            std::span<const CustomElementSite> custom_elements,
                                            std::string& error);

// Emits the `tick_presence` statements for one presence-controlled list (live row entering, item
// presence groups and exiting row completion/timeout/cap).
void emit_presence_list_tick(CppWriter& writer, const DynamicPlan& plan, const ListTemplate& list,
                             const std::vector<ComponentInstance>& instances,
                             std::span<const CustomElementSite> custom_elements = {});

// Emits `<Name>::tick_presence(double, bool)` and per-item presence tick helpers
// (emit_presence.cpp).
[[nodiscard]] bool emit_presence_sources(CppWriter& writer, const ir::Component& component,
                                         const DynamicPlan& plan,
                                         const std::vector<ComponentInstance>& instances,
                                         std::span<const CustomElementSite> custom_elements,
                                         std::string& error);

} // namespace tessera::compiler::codegen::internal
