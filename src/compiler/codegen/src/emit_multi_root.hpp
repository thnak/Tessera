// SPDX-License-Identifier: MIT

#pragma once

#include "codegen_internal.hpp"

#include <cstddef>
#include <string>

// Multi-root components in generated C++ (ADR-132, docs/specs/ir-v1-multi-root.md). A component
// whose root is a `Fragment` has no host node: build() appends its roots to the parent it is given,
// and the caller places them among its own children. A component whose root count can change (a
// conditional or list root, or a nested instance whose count can) records where its roots start
// so its own walk attaches in place, and reports its live count so the caller's walk skips them.
namespace tessera::compiler::codegen::internal {

struct DynamicPlan;

struct RootShape {
    bool multi = false;    // the root is a Fragment: an instance has no host node
    bool dynamic = false;  // the number of roots can change at run time
    std::size_t count = 1; // the number of roots when not dynamic (1 for a one-root component)
};

// The root shape of `component`; `module` resolves nested instances (null: none are multi-root).
[[nodiscard]] RootShape root_shape(const ir::IrModule* module, const ir::Component& component);
// The root shape of the component a `Component` node instantiates (one root when unknown).
[[nodiscard]] RootShape instance_root_shape(const ir::IrModule* module, const ir::Node& node);

// Makes a Static walk entry for an instance of a multi-root component count right: a fixed count
// becomes `entry.roots`, a changing one turns the entry into `DynamicChildKind::Roots`.
struct DynamicChild;
void classify_instance_entry(const ir::IrModule* module, const ir::Node& child,
                             DynamicChild& entry);

// The instance forms V1 does not generate for a multi-root component (ADR-132): a conditional
// instance, an explicit automationId, a `useRef` or `onSizeChange` on it (it has no node), and an
// instance whose root count changes inside a list template or as another instance's slot content.
// `node` is a `Component` node of `owner`; false with `error` set.
[[nodiscard]] bool check_multi_root_use(const ir::IrModule& module, const ir::Component& owner,
                                        const ir::Node& node, bool in_template,
                                        std::string& error);

// Header members of a multi-root component: `root_count()`, `place_roots()` and, when the count
// can change, the recorded start (`roots_index_`). Emits nothing for a one-root component.
void emit_multi_root_members(CppWriter& writer, const ir::IrModule& module,
                             const ir::Component& component, const DynamicPlan& plan);

} // namespace tessera::compiler::codegen::internal
