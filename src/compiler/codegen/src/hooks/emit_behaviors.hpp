// SPDX-License-Identifier: MIT

// ADR-064 item 7: the behavior surface of `<Component>.g.hpp` (docs/specs/behavior-hooks-v1.md
// section 9).
//
// A behavior is engine code, not generated code: the generated base owns one
// `tessera::ui::behavior::Instance` slot per behavior, attaches it after the target node exists,
// updates it when the hashed value options change, and detaches it in reverse order at unmount. The
// rules themselves live in `src/ui/behavior/`, so this TU is wiring only.
//
// Emission is conditional on `component.behaviors` being non-empty, which is what keeps every
// committed `.g.hpp` golden byte-identical (AGENTS.md: a golden moves only when its generator
// output really changed). A component that calls no behavior hook therefore generates no behavior
// code at all.

#pragma once

#include "core/codegen_internal.hpp"
#include "plan/emit_dynamic.hpp"
#include "plan/media_sites.hpp"

#include <set>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// The C++ member name of a behavior: its IR id without the `beh::` prefix, so `beh::press` becomes
// `press_`; the trailing underscore makes it a private field under the ADR-040 partitioning.
[[nodiscard]] std::string behavior_member(const ir::Behavior& behavior);

// True when the component declares at least one behavior.
[[nodiscard]] bool uses_behaviors(const ir::Component& component);

// True when the component itself drives something through the behavior seam: a behavior or the
// player of a `Video`/`AudioPlayer`.
[[nodiscard]] inline bool has_own_instances(const ir::Component& component) {
    return uses_behaviors(component) || !collect_media_sites(component.root).empty();
}

// True when a component instance in the subtree of `node` references a component that declares a
// behavior, directly or through its own instances. `depth` only bounds the walk (a reference cycle
// is rejected elsewhere).
[[nodiscard]] bool node_instances_use_behaviors(const ir::IrModule& module, const ir::Node& node,
                                                unsigned depth);

// True when the generated base needs the attach/refresh/detach_behaviors seam: the component
// declares a behavior itself, or one of its component instances (transitively) does, in which case
// the seam only forwards to the children (issue #1174); or the component (or a nested instance)
// uses a focus action, in which case the seam lends the instance the router's FocusManager.
[[nodiscard]] bool has_behavior_seam(const ir::Component& component,
                                     const std::vector<ComponentInstance>& instances);

// The accessor calls of the component's `useDeferredValue` behaviors (`beh_d_value()`). A marked
// setter calls each before it assigns, so the last settled value is the one the UI showed before
// the change (pending-ui-v1.md section 6).
[[nodiscard]] std::vector<std::string> deferred_accessor_calls(const ir::Component& component);

// Emits the private behavior slots: one `Instance` per behavior, named from its id. Emits nothing
// for a component without behaviors.
[[nodiscard]] bool emit_behavior_fields(CppWriter& writer, const ir::Component& component,
                                        std::string& error);

// Claims every generated behavior member name in the component's `names` set, so a TSX binding that
// collides with one is the usual `TESSERA_CODEGEN_UNSUPPORTED` collision instead of a
// redeclaration error.
[[nodiscard]] bool claim_behavior_names(const ir::Component& component,
                                        std::set<std::string>& names, std::string& error);

// Emits the behavior surface: one read accessor per output, the attach call in `build()`, the
// hashed update in the update pass, and the reverse-order detach in `unmount()`. Emits nothing for
// a component without behaviors.
[[nodiscard]] bool emit_behavior_accessors(CppWriter& writer, const ir::Component& component,
                                           std::string& error);

// Emits the public `attach_behaviors(tessera::ui::InputRouter&)` / `detach_behaviors()` pair the
// owner calls once the tree is built, plus the `refresh_behaviors()` the owner calls after an input
// dispatch. This is the seam that makes a behavior reachable at all: without it the generated base
// owns slots that nothing ever attaches (the defect #641 fixes).
//
// The router is the one service a behavior needs: it owns the scene's `FocusManager` and its
// `KeyBindingRegistry`, so a focus, keyboard or press behavior reads everything through it and
// never sees a window handle (ADR-020).
//
// A callback option (`ir::BehaviorArg::handler`) is passed as a 1-based handler id; the component
// then also gets `dispatch_behavior_accelerator(fired)`, which maps a fired accelerator binding to
// its handler id through the behavior and runs the handler. `bindings` resolves a `bind::` target.
//
// The three seam methods also recurse into the component instances that use behaviors, static
// members and per-item instances alike, so a library component that calls a behavior hook works
// when nested (issue #1174).
[[nodiscard]] bool emit_behavior_wiring(CppWriter& writer, const ir::Component& component,
                                        const std::vector<const ir::Binding*>& bindings,
                                        const std::vector<ComponentInstance>& instances,
                                        const DynamicPlan& plan, std::string& error);

// Whether any behavior of the component carries a callback option, which is what adds the
// `dispatch_behavior_accelerator` member.
[[nodiscard]] bool has_behavior_callbacks(const ir::Component& component);

// True when the component declares `dispatch_behavior_accelerator`: its own callback option, or an
// instance with behaviors it forwards the fired binding to (issue #1217).
[[nodiscard]] bool has_behavior_dispatch(const ir::Component& component,
                                         const std::vector<ComponentInstance>& instances);

} // namespace tessera::compiler::codegen::internal
