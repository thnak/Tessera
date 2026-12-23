// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/computed/sync_memo.hpp"

#include <cstddef>
#include <span>

namespace tessera::ui::style_apply {

// Computes one node's style for the sync below. The frame pipeline binds its
// `paint::StyleProvider`; tests pass a stub. Never null.
// Returns a reference so a provider that memoises (issue #711) is read without copying the map. It
// must stay valid until the next call.
using InteractionStyleFn = const style::ComputedStyle& (*)(void* context, const Node& node);

// Asked when a rendered node's style turns `visibility: hidden` or `display: none`: true keeps
// the node (and its subtree) rendered for now, because a transition of that property is running or
// about to start (`display` only with `transition-behavior: allow-discrete`; both keep the shown
// value for the whole run). The owner must get the node restyled once that transition finishes.
struct VisibilityHold {
    bool (*holds)(void* context, const Node& node, const style::ComputedStyle& after) = nullptr;
    void* context = nullptr;
};

struct InteractionStyleSyncResult {
    std::size_t nodes = 0;                  // visible nodes whose style was inspected
    std::size_t changed_pointer_events = 0; // nodes whose hit-test participation changed
    std::size_t changed_user_select = 0;    // nodes whose selection policy changed
    std::size_t changed_visibility = 0;     // nodes whose `visibility` hidden state changed
    std::size_t changed_cursor = 0;         // nodes whose resolved cursor kind changed
    std::size_t changed_touch_action = 0;   // nodes whose touch-action direction mask changed
};

// Copies the interaction properties the scene itself consumes from the computed style onto the
// nodes (stylesheet-v1 section 11, issues #213, #247 and #191):
//   pointer-events: auto|none -> Node::set_pointer_events (the hit test skips a `none` node but
//                                still searches its subtree, so a descendant with `auto`
//                                re-enables)
//   user-select: auto|none|text|all|contain -> Node::set_user_select
//                                (Node::text_selection_allowed gates the selection gesture;
//                                editable text ignores it; `contain` declares a selection scope,
//                                issue #1326 slice 3b)
//   visibility: visible|hidden|collapse -> Node::set_style_hidden (paint, hit testing and the
//                                accessibility tree skip the subtree; the layout box stays, so
//                                unlike `display: none` the parent does not reflow)
//   cursor: the CSS cursor keywords -> Node::set_cursor (the app maps the hovered node's kind onto
//                                the HAL's CursorShape; the scene never sees an OS cursor)
//   touch-action: auto|none|manipulation or a pan-*/pinch-zoom combination ->
//   Node::set_touch_action
//                                (the input pump intersects the mask up the ancestor chain when a
//                                drag or pinch starts, and refuses a scroll pan or pinch the chain
//                                does not permit; not inherited, so the chain walk is the
//                                resolution)
// Invisible subtrees are skipped, like painting and hit testing. Setters are no-ops when the value
// is unchanged, so a steady scene stays clean. This is the interaction half of the
// computed-style -> scene seam; it runs next to `paint::sync_scene_style` (which owns z-index,
// transform, shadow reach and glass), after layout has written the bounds.
//
// `pointer-events`, `user-select`, `visibility` and `cursor` are inherited, so storing each node's
// computed value is the ancestor resolution: a `none` parent with an explicit `auto` child computes
// `auto` on the child, exactly as CSS does. `touch-action` is NOT inherited: each node stores its
// own computed mask and the input pump intersects the chain at gesture start, which is the spec's
// effective value. `visibility` is the exception in V1: a hidden subtree is not walked, so a
// descendant cannot re-enable itself (see the note on `Node::set_style_hidden`). `cursor` resolves
// an unrecognised keyword or an unsupported `url()` list to `auto`, so V1 never hands the platform
// a shape it did not implement.
InteractionStyleSyncResult sync_interaction_style(Node& root, InteractionStyleFn compute,
                                                  void* context, style::SyncMemo* memo = nullptr,
                                                  VisibilityHold hold = {});
// With a `memo` a node whose style is unchanged since the last call is not re-read; its hidden
// state decides whether the walk goes on below it.

// The same sync over `roots` and their subtrees only, for a caller that can prove every other node
// kept its computed style, its structure and its `visible()` (see `FramePipeline`). A root below a
// node the whole walk would not enter is skipped. The memo is not swept, so entries for the nodes
// left alone survive.
InteractionStyleSyncResult sync_interaction_style_scoped(std::span<const Node* const> roots,
                                                         InteractionStyleFn compute, void* context,
                                                         style::SyncMemo* memo = nullptr,
                                                         VisibilityHold hold = {});

} // namespace tessera::ui::style_apply
