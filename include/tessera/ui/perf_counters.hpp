// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace tessera::ui::perf {

// Counts of whole-tree work, so a change that should cost O(changed) can be asserted instead of
// inferred from a timing: a counter moves once per pass (or by a pass's node count), never per node
// on a hot path. Process-wide and relaxed; a test or a bench takes a snapshot before and after.
//
// What each one counts (a "walk" visits nodes of the tree, not only the changed ones):
//   StyleTreeRebuild      the selector tree was rebuilt from scratch (every node recaptured)
//   StyleNodesResolved    nodes whose computed style was recomputed (cascade, not a memo hit)
//   WholeWalkSync         the style sync ran its whole-tree interaction/animation walks
//   ScopedSync            the style sync ran only over the restyled subtrees
//   LayoutInputForceAll   the layout input was rebuilt for the whole tree (no reuse)
//   LayoutInputNodes      nodes the layout input pass visited (rebuilt, not kept from last frame)
//   LayoutYogaLaid        Yoga laid a node out (a layout visit that was not served from its cache)
//   LayoutYogaMeasured    Yoga measured a node (a sizing visit that missed its measurement cache)
//   LayoutYogaCachedLayout   a layout visit answered from the node's cached layout
//   LayoutYogaCachedMeasure  a sizing visit answered from the node's measurement cache
//                         (these four need `layout::enable_yoga_event_counters()`; they stay 0
//                         otherwise, so a build that does not ask pays nothing per node)
//   LayoutNodesDirtied    nodes the retained-tree sync turned from clean to dirty (a restyle, a
//   text
//                         or grid-input change, or a child list that was edited); Yoga propagates
//                         the flag to the owners, which are not counted again
//   A11yBuild             an accessibility tree build
//   A11yModalVisits       nodes visited looking for the modal dialog (a full-tree walk per build)
//   PaintCacheInvalidate  the paint cache was dropped for a style generation
//   PaintCacheNarrowInvalidate  the paint records of the restyled subtrees only were dropped
//   RestyleLayoutRound    one restyle-and-layout sequence (a frame runs several when lists realize)
//   PaintPass             one `paint_scene` call
//   PaintNodes            nodes that painted their own visuals (not replayed from a cache)
//   PaintCulledNodes      nodes the paint pass skipped for lying outside the cull rect
//   BgLayerHit/Miss/Evict the background-image parse cache: a style identity found, parsed again,
//   or
//                         pushed out for room (ADR-087 follow-up: is the 64-entry bound thrashing)
//   StyleMatchRuns        nodes whose computed style went through the selector match (every
//   restyled
//                         node does: the memo needs the matched rule list for its key; ADR-088)
//   StyleMemoHit          of those, nodes whose (parent style, matched rules) was already resolved,
//   so
//                         the cascade and merge were skipped; the rest are StyleMemoMiss
//   AnimationEventsDropped  animation or transition events dropped by the full queue (256); a
//                         handler's `onAnimationEnd` was lost, so this should stay 0
//   WindowFallback*       a windowable list realized every row (ADR-087 amendment 1): its children
//                         are not a column, there is no scroller, it is short, or the scroller has
//                         no extent yet
//   DependencyWalkVisits  nodes the fused damage dependency walk (filter, blend, glass) visited
//                         this frame, published once per presented frame; 0 on a tree with no such
//                         effect (the walk early-outs). The per-kind entry points publish once per
//                         call. (Before the fusion there were three walks and three publishes.)
//   TextMeasureHit/Miss/Evict  the layout TextMeasureCache: a lookup the cache answered, a miss
//                         that measured, and an entry pushed out for room (Phase 1 promotion of
//                         the cache's local Stats; mirrors TextMeasureCache::Stats exactly)
//   SinkShapeHit/Miss     the paint sink's glyph-shape TextRequestCache: find() hits and misses
//                         (a miss shapes and inserts); one bump per drawn text run
//   FontFeatureInternDropped  a new FontFeatures list fell back to "no features" because the
//                         256-entry intern table was full (issues #998, #1011)
//   TextFeatureRunsInternDropped  a new per-span feature-run table fell back to the paragraph's
//                         features because its 256-entry intern table was full (issue #1031)
//   TextSizeRunsInternDropped  a new per-span font-size run table fell back to the paragraph's
//                         size for the same reason (issue #1004)
enum class Counter : std::uint8_t {
    StyleTreeRebuild,
    StyleNodesResolved,
    WholeWalkSync,
    ScopedSync,
    LayoutInputForceAll,
    LayoutInputNodes,
    LayoutYogaLaid,
    LayoutYogaMeasured,
    LayoutYogaCachedLayout,
    LayoutYogaCachedMeasure,
    LayoutNodesDirtied,
    A11yBuild,
    A11yModalVisits,
    PaintCacheInvalidate,
    PaintCacheNarrowInvalidate,
    RestyleLayoutRound,
    PaintPass,
    PaintNodes,
    PaintCulledNodes,
    BgLayerHit,
    BgLayerMiss,
    BgLayerEvict,
    StyleMatchRuns,
    StyleMemoHit,
    WindowFallbackNotColumn,
    WindowFallbackNoScroller,
    WindowFallbackSmall,
    WindowFallbackNoViewport,
    AnimationEventsDropped,
    DependencyWalkVisits,
    TextMeasureHit,
    TextMeasureMiss,
    TextMeasureEvict,
    SinkShapeHit,
    SinkShapeMiss,
    // Custom-element lifecycle calls the host drove (docs/specs/custom-elements-v1.md section
    // 11.5): attach, update, event and detach are bumped by `ElementHost`; `Render` is reserved
    // for the render slice, which alone can stamp `element.render` (there is no `on_render` yet).
    ElementAttach,
    ElementUpdate,
    ElementEvent,
    ElementRender,
    ElementDetach,
    FontFeatureInternDropped,
    TextFeatureRunsInternDropped,
    TextSizeRunsInternDropped,
    Count,
};

inline constexpr std::size_t kCounterCount = static_cast<std::size_t>(Counter::Count);

inline constexpr std::array<std::string_view, kCounterCount> kCounterNames = {
    "style_tree_rebuild",
    "style_nodes_resolved",
    "whole_walk_sync",
    "scoped_sync",
    "layout_input_force_all",
    "layout_input_nodes",
    "layout_yoga_laid",
    "layout_yoga_measured",
    "layout_yoga_cached_layout",
    "layout_yoga_cached_measure",
    "layout_nodes_dirtied",
    "a11y_build",
    "a11y_modal_visits",
    "paint_cache_invalidate",
    "paint_cache_narrow",
    "restyle_layout_round",
    "paint_pass",
    "paint_nodes",
    "paint_culled_nodes",
    "bg_layer_hit",
    "bg_layer_miss",
    "bg_layer_evict",
    "style_match_runs",
    "style_memo_hit",
    "window_fallback_not_column",
    "window_fallback_no_scroller",
    "window_fallback_small",
    "window_fallback_no_viewport",
    "animation_events_dropped",
    "dependency_walk_visits",
    "text_measure_hit",
    "text_measure_miss",
    "text_measure_evict",
    "sink_shape_hit",
    "sink_shape_miss",
    "element_attach",
    "element_update",
    "element_event",
    "element_render",
    "element_detach",
    "font_feature_intern_dropped",
    "text_feature_runs_intern_dropped",
    "text_size_runs_intern_dropped",
};

using CounterSnapshot = std::array<std::uint64_t, kCounterCount>;

namespace detail {
// An inline variable, not a function-local static: no initialisation guard on the increment.
inline std::array<std::atomic<std::uint64_t>, kCounterCount> g_counters{};
} // namespace detail

inline void bump(Counter counter, std::uint64_t amount = 1) noexcept {
    detail::g_counters[static_cast<std::size_t>(counter)].fetch_add(amount,
                                                                    std::memory_order_relaxed);
}

[[nodiscard]] inline CounterSnapshot snapshot() noexcept {
    CounterSnapshot out{};
    for (std::size_t i = 0; i < kCounterCount; ++i) {
        out[i] = detail::g_counters[i].load(std::memory_order_relaxed);
    }
    return out;
}

// What moved between two snapshots (`after` taken later).
[[nodiscard]] inline CounterSnapshot delta(const CounterSnapshot& before,
                                           const CounterSnapshot& after) noexcept {
    CounterSnapshot out{};
    for (std::size_t i = 0; i < kCounterCount; ++i) {
        out[i] = after[i] - before[i];
    }
    return out;
}

inline void reset() noexcept {
    for (auto& counter : detail::g_counters) {
        counter.store(0, std::memory_order_relaxed);
    }
}

} // namespace tessera::ui::perf
