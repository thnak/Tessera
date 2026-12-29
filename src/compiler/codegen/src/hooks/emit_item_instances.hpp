// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "elements/emit_custom_elements.hpp"
#include "plan/emit_dynamic.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {

// Calls `method` on every live per-item component instance of the plan (for example `mount`,
// `update`, `unmount`, `attach_scheduler`). `argument` is appended inside the call parentheses
// (`""` for the parameterless lifecycle methods). `reverse` walks each item table backwards, which
// the teardown paths need (a later item unmounts first).
// `only_behaviors`, when set, skips the instances whose component declares no behavior (the
// attach/refresh/detach_behaviors recursion, issue #1174).
// `mount_context`, when set, makes a "mount" call of an instance that uses services go through
// `tessera::appfw::mount_child` with the owner's kept context (issue #1216).
void emit_item_instance_calls(CppWriter& writer, const DynamicPlan& plan, std::string_view method,
                              std::string_view argument = {}, bool reverse = false,
                              const std::vector<ComponentInstance>* only_behaviors = nullptr,
                              const std::vector<ComponentInstance>* mount_context = nullptr);

// Per-item dispatch of a fired accelerator to the item instances that have behaviors: emits a
// `return true` the moment one handled it (#1217).
void emit_item_instance_dispatch(CppWriter& writer, const DynamicPlan& plan,
                                 std::string_view argument,
                                 const std::vector<ComponentInstance>& instances);

// True when the instance with this ordinal references a component that uses behaviors.
[[nodiscard]] bool instance_has_behaviors(const std::vector<ComponentInstance>& instances,
                                          unsigned ordinal);

// True when the plan owns at least one per-item component instance.
[[nodiscard]] bool plan_has_item_instances(const DynamicPlan& plan);

// Emits the teardown of the item records a reconcile dropped (`tessera_old_items` slots not marked
// in `tessera_reused`): unmount, behavior detach and scheduler detach of their component
// instances before the subtree dies. Shared by the eager and the virtual reconcile; emits nothing
// for a template without component instances.
void emit_item_teardown(CppWriter& writer, const ListTemplate& list,
                        const std::vector<ComponentInstance>& instances);

// Hands a new or revived item instance (`field`) the context values the owner holds for it.
void emit_item_context_seed(CppWriter& writer, const std::vector<ItemContext>& contexts,
                            const std::string& field);

// Emits the code that re-attaches a revived row's component instances to the owner, mirroring a
// freshly built item (mount, scheduler, behavior router). `item` names the revived item record.
void emit_item_revive(CppWriter& writer, const ListTemplate& list,
                      const std::vector<ComponentInstance>& instances, const std::string& item);

// The id-slot bookkeeping of a parking list: parked rows keep their slots reserved, and
// `tessera_revived` is the record a hit moves out of the table.
void emit_parked_id_bound(CppWriter& writer, const ListTemplate& list);

void emit_parked_id_used(CppWriter& writer, const ListTemplate& list);

// The `else if` arm of the reuse chain that revives a parked row (nothing for a list that does
// not park).
void emit_item_revive_branch(CppWriter& writer, const ListTemplate& list,
                             const std::vector<ComponentInstance>& instances,
                             const std::string& at_base, bool has_custom_elements = false);

// Emits the loop that parks every item record a reconcile dropped (after emit_item_teardown).
void emit_item_park(CppWriter& writer, const ListTemplate& list,
                    std::span<const CustomElementSite> custom_elements = {});

} // namespace tessera::compiler::codegen::internal
