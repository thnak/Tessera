// SPDX-License-Identifier: MIT
//
// The style-to-scene sync half of `FramePipeline` (issue #735, slice B). Split out of
// `frame_pipeline.cpp`, which is at its size limit: the sync is one responsibility (apply computed
// style to the scene, then start the transitions and animations it declares) and the rest of the
// file is the tick, damage and paint halves.
//
// `sync_style` walks the whole tree. `sync_style_scoped` visits only the restyled subtrees and the
// ancestors that refold `glass_subtree`, and is sound only when the caller can prove every other
// node kept its style and its box - which is exactly what the layout-unchanged gate proves.

#include "node_lookup.hpp"
#include "style_diff.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/animation/loop_bridge.hpp"
#include "tessera/ui/animation/property_dirty.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"
#include "tessera/ui/style_apply/interaction_style_sync.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace tessera::ui::frame {

void FramePipeline::set_suppress_presence(bool suppress) const noexcept {
    suppress_presence_ = suppress;
}

namespace {

namespace rhi = tessera::rendering::rhi;

// Adapts the paint provider (compiled stylesheet, animation overlay or a test stub) to the
// interaction sync so the scene gets `pointer-events`/`user-select` from the same computed style
// paint and layout see.
const style::ComputedStyle& interaction_style_thunk(void* context, const Node& node) {
    return static_cast<paint::StyleProvider*>(context)->resolve(node);
}

// The bridge's starting-style resolver (issue #1313): the provider computes the after-change style
// with matching `@starting-style` rules applied in addition. Only called for a node entering the
// rendered tree, and only passed when the sheet has any starting-style rule.
std::optional<style::ComputedStyle> starting_style_thunk(void* context, const Node& node) {
    return static_cast<paint::StyleProvider*>(context)->starting_style(node);
}

// The bridge's per-node view resolver (issue #1721 slice 3): the pipeline owns the pairs, so
// it hands itself as the dedicated view context; the thunk creates the node's pair on first ask.
animation::ViewTimelinePair view_timeline_thunk(void* view_context, std::uint64_t node_id) {
    return static_cast<FramePipeline*>(view_context)->view_pair_for(node_id);
}

// The exit hold of a `visibility` transition: the bridge knows what is running and what the sync
// that follows will start.
struct HoldContext {
    const animation::StyleBridge* bridge;
    const animation::AnimationRuntime* runtime;
    bool suppress_presence;
};

bool visibility_hold_thunk(void* context, const Node& node, const style::ComputedStyle& after) {
    const auto& hold = *static_cast<const HoldContext*>(context);
    return hold.bridge->holds_visibility(*hold.runtime, node, after, hold.suppress_presence);
}

// An empty `@keyframes` table for a sheet without animations or a pipeline with no keyframes
// installed. A namespace-scope object rather than a function-local static, so the style stage does
// not pay a thread-safe-init guard per frame.
const std::vector<style::KeyframeBlock> kNoKeyframes;

} // namespace

paint::SceneStyleSyncResult FramePipeline::sync_style_scoped(Node& root,
                                                             paint::StyleProvider& styles,
                                                             std::span<const Node* const> roots,
                                                             const FrameTick& tick, bool force,
                                                             bool shape_proven) const {
    if (!force && !tick.needs_style && !tick.needs_layout) {
        style_bridge_snapshot_ = {};
        return {};
    }
    DiffingStyleProvider diffing(styles, previous_styles_, ++style_sync_generation_,
                                 style_diff_changed_);
    paint::SceneStyleSyncResult result =
        paint::sync_scene_style_scoped(diffing, roots, config_.glass, &scene_sync_memo_);
    // No `prune()` here, deliberately. `prune()` drops every node this pass did not visit, and a
    // scoped pass visits only the restyled subtrees - so pruning would erase the diff baseline for
    // every unchanged node. The next change to one of those nodes would then read as a first
    // sighting, which `DiffingStyleProvider` correctly treats as "not a change", and the frame
    // would plan no redraw (a stale frame). The baseline for an unvisited node is still accurate
    // because the gate proved its style did not change; a node that left the tree keeps a stale
    // entry until the next unscoped sync prunes it, which is a bounded, harmless leak (a reused id
    // can only cause a spurious repaint, never a missed one).
    if (!diffing.changed().empty()) {
        // Resolve just the changed ids, not a map of the whole tree (issue #735, slice H).
        detail::NodeLookup lookup(node_lookup_buffer_);
        detail::resolve_ids(root, lookup, diffing.changed(),
                            [](const auto& entry) { return entry.first; });
        for (const auto& [id, opacity_changed] : diffing.changed()) {
            if (Node* node = lookup.find(id); node != nullptr) {
                if (opacity_changed) {
                    node->mark_subtree_dirty(Dirty::Paint | Dirty::Render);
                } else {
                    node->mark_dirty(Dirty::Paint | Dirty::Render);
                }
            }
        }
    }
    // Interaction state and the transition/animation bridge still walk the whole tree: both diff
    // against a per-node snapshot, so scoping them needs the same "unchanged" proof per node that
    // the scene sync gets from the gate. Kept whole here so this slice changes one walk, not three.
    const std::vector<style::KeyframeBlock>& keyframes =
        style_keyframes_ != nullptr ? *style_keyframes_ : kNoKeyframes;
    const bool scoped_walks =
        whole_walk_done_ &&
        (shape_proven || whole_walk_structure_epoch_ == scene_structure_epoch()) &&
        whole_walk_visibility_epoch_ == scene_visibility_epoch();
    const animation::StyleBridge::StartingStyleFn starting_style =
        styles.has_starting_style() ? &starting_style_thunk : nullptr;
    ui::perf::bump(scoped_walks ? ui::perf::Counter::ScopedSync : ui::perf::Counter::WholeWalkSync);
    HoldContext hold{&style_bridge_state_, animations_, suppress_presence_};
    if (scoped_walks) {
        style_apply::sync_interaction_style_scoped(roots, &interaction_style_thunk, &styles,
                                                   &interaction_sync_memo_,
                                                   {&visibility_hold_thunk, &hold});
        style_bridge_snapshot_ = style_bridge_state_.sync_scoped(
            *animations_, roots, &interaction_style_thunk, &styles, keyframes, {},
            timeline_binding(), &view_timeline_thunk, const_cast<FramePipeline*>(this),
            suppress_presence_, starting_style, &styles);
    } else {
        style_apply::sync_interaction_style(root, &interaction_style_thunk, &styles,
                                            &interaction_sync_memo_,
                                            {&visibility_hold_thunk, &hold});
        style_bridge_snapshot_ = style_bridge_state_.sync(
            *animations_, root, &interaction_style_thunk, &styles, keyframes, {},
            timeline_binding(), &view_timeline_thunk, const_cast<FramePipeline*>(this),
            suppress_presence_, starting_style, &styles);
        note_whole_walk();
    }
    if (!style_bridge_snapshot_.ids.empty() || animations_->pending_events() > 0) {
        loop_->request_frame();
    }
    return result;
}

void FramePipeline::note_whole_walk() const {
    whole_walk_done_ = true;
    whole_walk_structure_epoch_ = scene_structure_epoch();
    whole_walk_visibility_epoch_ = scene_visibility_epoch();
}

paint::SceneStyleSyncResult FramePipeline::sync_style(Node& root, paint::StyleProvider& styles,
                                                      const FrameTick& tick, bool force) const {
    if (!force && !tick.needs_style && !tick.needs_layout) {
        style_bridge_snapshot_ = {};
        return {};
    }
    DiffingStyleProvider diffing(styles, previous_styles_, ++style_sync_generation_,
                                 style_diff_changed_);
    paint::SceneStyleSyncResult result =
        paint::sync_scene_style(root, diffing, config_.glass, &scene_sync_memo_);
    diffing.prune();
    if (!diffing.changed().empty()) {
        detail::NodeLookup lookup(node_lookup_buffer_);
        detail::resolve_ids(root, lookup, diffing.changed(),
                            [](const auto& entry) { return entry.first; });
        for (const auto& [id, opacity_changed] : diffing.changed()) {
            Node* const target = lookup.find(id);
            if (target == nullptr) {
                continue;
            }
            if (opacity_changed) {
                target->mark_subtree_dirty(Dirty::Paint | Dirty::Render);
            } else {
                target->mark_dirty(Dirty::Paint | Dirty::Render);
            }
        }
    }
    // Interaction state the scene consumes (`pointer-events`, `user-select`; stylesheet-v1 section
    // 11, issue #247), same seam and frame so the halves never disagree about a restyled node.
    HoldContext hold{&style_bridge_state_, animations_, suppress_presence_};
    style_apply::sync_interaction_style(root, &interaction_style_thunk, &styles,
                                        &interaction_sync_memo_, {&visibility_hold_thunk, &hold});
    // Transition and animation declarations become real here (issue #271): the diff against the
    // previous style starts the transitions the new style declares, and the animation sync
    // reconciles the running set against `animation-*`. Both feed the runtime the next tick
    // samples.
    const animation::StyleBridge::StartingStyleFn starting_style =
        styles.has_starting_style() ? &starting_style_thunk : nullptr;
    style_bridge_snapshot_ = style_bridge_state_.sync(
        *animations_, root, &interaction_style_thunk, &styles,
        style_keyframes_ != nullptr ? *style_keyframes_ : kNoKeyframes, {}, timeline_binding(),
        &view_timeline_thunk, const_cast<FramePipeline*>(this), suppress_presence_, starting_style,
        &styles);
    ui::perf::bump(ui::perf::Counter::WholeWalkSync);
    note_whole_walk();
    if (!style_bridge_snapshot_.ids.empty() || animations_->pending_events() > 0) {
        // The transition or animation starts now, after this tick already decided whether the loop
        // may idle: ask for the next frame so the first sample is rendered.
        loop_->request_frame();
    }
    return result;
}

void FramePipeline::sample_started_animations(Node& root) {
    if (style_bridge_snapshot_.ids.empty()) {
        return;
    }
    if (!interpolate_) {
        // Paint interpolation is off, but the host still needs the started entries' zero-time
        // samples so a layout transition can be laid out at its from size this frame (#1313).
        animation::tick_animations_into(*animations_, *loop_, current_animation_, 0.0);
        return;
    }
    sample_zero_time(root);
}

void FramePipeline::sample_zero_time(Node& root) {
    // Retained like the tick's own result (Campaign Phase 2, P3): the zero-time sample of the
    // just-started animations lands in the same buffer the next `tick()` will refill.
    animation::tick_animations_into(*animations_, *loop_, current_animation_, 0.0);
    const animation::AnimationTickResult& first = current_animation_;
    detail::NodeLookup lookup(node_lookup_buffer_);
    detail::resolve_samples(root, lookup, first.samples);
    for (const animation::AnimationSample& sample : first.samples) {
        Node* const target = lookup.find(sample.target);
        if (target == nullptr) {
            continue;
        }
        capture_paint_sample(current_samples_, *target, sample.declarations,
                             sample.transform ? &*sample.transform : nullptr, sample.paint,
                             sample.raw_paint);
        interpolated_valid_ = false;
        if (const auto captured = current_samples_.find(sample.target);
            captured != current_samples_.end() && !previous_samples_.contains(sample.target)) {
            previous_samples_[sample.target] = captured->second;
        }
        const Dirty dirty = animation::dirty_for_declarations(sample.declarations);
        if (dirty != Dirty::Clean) {
            target->mark_dirty(dirty);
        }
    }
}

} // namespace tessera::ui::frame
