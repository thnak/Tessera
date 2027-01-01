// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/animation_start.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/animation/scroll_timeline.hpp"
#include "tessera/ui/animation/transition.hpp"
#include "tessera/ui/animation/transition_runtime.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/computed/sync_memo.hpp"
#include "tessera/ui/style/syntax/keyframes.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace tessera::ui::animation {

// Computes one node's style for the walk below. The frame pipeline binds its
// `paint::StyleProvider`; tests pass a stub. Mirrors `style::InteractionStyleFn` so
// `tessera_animation` stays free of a paint dependency. Never null.
using StyleBridgeFn = const style::ComputedStyle& (*)(void* context, const Node& node);

// Fills the `view` pair of the binding a node scrubs against (issue #1721 slice 3): the frame
// pipeline's owner of the per-node `ViewTimeline`s answers `(x, y)` for the node, creating the
// pair on first ask. `context` is a dedicated owner pointer (NOT the compute context, which is
// the style provider): the pipeline passes itself. An all-null pair (no resolver installed)
// keeps `view()` specs clock-driven — the scene-free/test contract slice 2 used for scroll().
using ViewTimelineFn = ViewTimelinePair (*)(void* context, std::uint64_t node_id);

struct StyleBridgeResult {
    std::size_t nodes = 0;               // rendered nodes whose style was resolved
    std::size_t transitions_started = 0; // transition entries started by this sync
    std::size_t animations_started = 0;  // animation entries started by this sync
    std::size_t animations_stopped = 0;  // animation entries removed by this sync
    std::vector<AnimationId> ids;        // every id started, transitions then animations
};

// Computed style -> CSS transitions and animations, per node, once per style stage (issue #271).
//
// This is the missing production caller of `start_style_transitions`, and the frame-pipeline half
// of `sync_style_animations`: before it, a stylesheet could declare `transition: opacity 200ms
// linear` or `animation: fade 1s` and nothing ran, because only tests drove the runtime.
//
// Transitions need a "before" style, so the bridge keeps one snapshot per node that declares a
// transition, and per node under one that transitions `color` (inherited color fades with it,
// animation-v1 section 1.1). Snapshots exist only for those nodes, which keeps a large static tree
// from paying a full `ComputedStyle` per node; the trade-off is recorded in animation-runtime/
// section 9: a transition declaration that appears in the *same* style change as the property
// change has no baseline and therefore starts on the next change instead of that one.
//
// The sync is change-driven, one walk per style stage, so it never runs on a paint-only frame.
class StyleBridge {
public:
    // Resolves a node's starting style for a node entering the rendered tree (issue #1313); null
    // when the sheet has no `@starting-style` rules or none match. `node` is the same node
    // `compute` was just called for.
    using StartingStyleFn = std::optional<style::ComputedStyle> (*)(void* context,
                                                                    const Node& node);

    // Walks `root`, resolving each rendered node's style once. `keyframes` is the compiled sheet's
    // `@keyframes` table and may be empty (a sheet without animations), in which case the animation
    // half is a no-op. `on_complete` is the runtime's completion callback for started transitions.
    // `timelines` is the borrowed source bound animations scrub against (issue #1721 slices 2-3:
    // the root-scroller pair plus this node's view timeline); the frame pipeline passes both.
    // An empty binding keeps bound specs clock-driven. Every sync overload takes the same pair,
    // and the per-node owner (`FramePipeline` via `ViewTimelineFn`) fills the view member in.
    StyleBridgeResult sync(AnimationRuntime& runtime, const Node& root, StyleBridgeFn compute,
                           void* context, const std::vector<style::KeyframeBlock>& keyframes,
                           AnimationCallback on_complete = {}, TimelineBinding timelines = {},
                           ViewTimelineFn resolve_view = nullptr, void* view_context = nullptr,
                           bool suppress_presence = false, StartingStyleFn starting_style = nullptr,
                           void* starting_context = nullptr);

    // The same walk over `roots` and their subtrees only, for a caller that can prove every other
    // node kept its computed style, its structure and its `visible()`. It never erases a snapshot
    // or sweeps the idle memo: both drop what the walk did not reach, and a scoped walk reaches
    // only the restyled subtrees. A root below a node the whole walk would not enter is skipped.
    StyleBridgeResult sync_scoped(AnimationRuntime& runtime, std::span<const Node* const> roots,
                                  StyleBridgeFn compute, void* context,
                                  const std::vector<style::KeyframeBlock>& keyframes,
                                  AnimationCallback on_complete = {},
                                  TimelineBinding timelines = {},
                                  ViewTimelineFn resolve_view = nullptr,
                                  void* view_context = nullptr, bool suppress_presence = false,
                                  StartingStyleFn starting_style = nullptr,
                                  void* starting_context = nullptr);

    // Whether a node whose computed style (`after`) just turned `visibility: hidden` must stay
    // rendered: a `visibility` transition is running on it or an ancestor, or the next sync will
    // start one. Answered before that sync, for `style_apply::VisibilityHold` (issue #1313).
    [[nodiscard]] bool holds_visibility(const AnimationRuntime& runtime, const Node& node,
                                        const style::ComputedStyle& after,
                                        bool suppress_presence) const;

    // Drops every snapshot: the next sync re-establishes the baseline and starts nothing.
    void clear() {
        previous_.clear();
        rendered_.clear();
        idle_memo_.clear();
    }

    // Nodes with a retained style snapshot (diagnostics and tests).
    [[nodiscard]] std::size_t tracked() const {
        return previous_.size();
    }

private:
    struct TrackedStyle {
        style::ComputedStyle style;
        std::uint64_t generation = 0;
        // The used box measured when this snapshot was taken, i.e. under `style`. It is the
        // "before" side of an intrinsic-size interpolation when the next change is diffed
        // (issue #1313).
        UsedBoxSize used;
    };

    // A `color` change an ancestor is fading, for the descendants that inherit it
    // (animation-v1 section 1.1).
    struct ColorRun {
        std::string from;  // the ancestor's computed color before the change
        std::string to;    // and after it
        std::string shown; // what is on screen as the change starts
        TransitionSpec spec;
    };

    // What the walk hands from a node to its children.
    struct ColorInheritance {
        // An ancestor declares a `color` transition: keep a before-change style for this node.
        bool watched = false;
        const ColorRun* run = nullptr;
    };

    // For a node without its own `color` transition whose computed color changed from `before`:
    // fades it along `run` when the change is the ancestor's, and otherwise drops what it had
    // inherited so the new color shows. Returns whether the change was the ancestor's.
    static bool follow_inherited_color(AnimationRuntime& runtime, std::uint64_t target,
                                       const style::ComputedStyle& before,
                                       const style::ComputedStyle& after, const ColorRun* run,
                                       StyleBridgeResult& result);

    // Stops the inherited color transition on `target`, running or holding its end value.
    static void stop_inherited_color(AnimationRuntime& runtime, std::uint64_t target);

    // Whether any ancestor of `node` declares a `color` transition.
    [[nodiscard]] bool color_watched_above(const Node& node, StyleBridgeFn compute,
                                           void* context) const;

    // Stops every animation and transition on `node` and its descendants.
    void end_subtree(AnimationRuntime& runtime, const Node& node, StyleBridgeResult& result);

    // Returns whether a style snapshot was retained for `node`.
    void sync_node(AnimationRuntime& runtime, const Node& node, StyleBridgeFn compute,
                   void* context, const std::vector<style::KeyframeBlock>& keyframes,
                   const AnimationCallback& on_complete, std::uint64_t generation,
                   StyleBridgeResult& result, TimelineBinding timelines,
                   ViewTimelineFn resolve_view, void* view_context, bool suppress_presence,
                   StartingStyleFn starting_style, void* starting_context, bool hidden,
                   const ColorInheritance& inherited);

    std::unordered_map<NodeId, TrackedStyle> previous_;
    // Nodes observed in the rendered tree since they last left it, stamped per sync generation.
    // Populated only when the provider's sheet carries `@starting-style` rules (issue #1313), so a
    // sheet without them pays nothing.
    std::unordered_map<NodeId, std::uint64_t> rendered_;
    // Nodes whose style declared no transition and no animation the last time they were seen. The
    // same style (by identity) declares none now either, so the walk skips parsing it again.
    style::SyncMemo idle_memo_;
    // Scratch for `end_subtree`: the targets the runtime holds, sorted.
    std::vector<std::uint64_t> targets_;
    // Bumped per sync so entries for nodes that left the rendered tree can be erased afterwards
    // without a second lookup.
    std::uint64_t generation_ = 0;
};

} // namespace tessera::ui::animation
