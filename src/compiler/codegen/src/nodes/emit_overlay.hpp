// SPDX-License-Identifier: MIT

// ADR-081 (docs/design/overlay-lowering.md): the generated half of the declarative `<Overlay>`
// element.
//
// An Overlay owns no scene node where it is written. Its one child subtree is built once, in
// build(), into an ownership slot (`overlay_<n>_owned_`), so every binding of that subtree keeps
// its node pointers whether or not the overlay is open: the same shape as a conditional branch
// that is detached, with the host's overlay content root as the attach point instead of a sibling
// position. A private `tessera::ui::OverlayBinding` is built in mount() over the window's
// OverlayHost (the built-in `OverlayService`); its content callback moves the subtree into the
// host's content root and its unmount callback takes it back before the host destroys that root,
// on every close path. apply_state() hands the `open` prop and the anchor to the binding, which
// acts on edges of the prop.
//
// Emission is conditional on the plan having an overlay, so every other component generates not
// one byte of it.

#pragma once

#include "emit_node_groups.hpp"
#include "plan/emit_dynamic.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {

// Emits the Overlay node of `context` in place of a scene node: the child subtree is built and
// moved into the ownership slot, nothing is attached to the parent. Advances the node counters the
// way a normal node does so every later ordinal stays aligned with the other collectors.
[[nodiscard]] bool emit_overlay_node(NodeEmitContext& context);

// The private members of every overlay of the plan (the ownership slot, the live pointers and
// the binding).
void emit_overlay_fields(CppWriter& writer, const DynamicPlan& plan);

// The statements mount() runs once the services are attached: build each binding.
[[nodiscard]] bool emit_overlay_mount(CppWriter& writer, const ir::Component& component,
                                      const std::vector<const ir::Binding*>& bindings,
                                      const DynamicPlan& plan, std::string& error);
// The statements unmount() starts with: take the subtree back and close the entry.
void emit_overlay_unmount(CppWriter& writer, const DynamicPlan& plan);
// The statements apply_state() runs: the anchor and the `open` prop, handed to the binding.
[[nodiscard]] bool emit_overlay_update(CppWriter& writer, const ir::Component& component,
                                       const DynamicPlan& plan, std::string& error);

} // namespace tessera::compiler::codegen::internal
