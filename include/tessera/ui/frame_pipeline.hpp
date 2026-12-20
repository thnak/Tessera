// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/damage.hpp"
#include "tessera/rendering/redraw_plan.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/animation/spring_runtime.hpp"
#include "tessera/ui/animation/style_bridge.hpp"
#include "tessera/ui/frame/frame_scroll_timeline.hpp"
#include "tessera/ui/frame/frame_view_timeline.hpp"
#include "tessera/ui/frame/layout_motion.hpp"
#include "tessera/ui/frame/tick_host.hpp"
#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/frame_lookup_buffer.hpp"
#include "tessera/ui/frame_stage_timer.hpp"
#include "tessera/ui/frame_types.hpp"
#include "tessera/ui/layout/damage_pass.hpp"
#include "tessera/ui/paint/background_layer_cache.hpp"
#include "tessera/ui/paint/image_media.hpp"
#include "tessera/ui/paint/layer_promotion.hpp"
#include "tessera/ui/paint/paint_cache.hpp"
#include "tessera/ui/paint/paint_hook_mux.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/scene_style_sync.hpp"
#include "tessera/ui/scene/dirty_pass.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tessera::runtime {
class RuntimeLoop;
}

namespace tessera::diagnostics {
class TraceRecorder;
}

namespace tessera::ui::frame {

struct FramePipelineConfig {
    float dpi_scale = 1.0f;
    float damage_margin = 0.0f;
    rendering::RedrawPolicy redraw_policy{};
    // Paint-only interpolation between ticks (runtime-config `animationInterpolation`). On by
    // default, like the runtime config; a render that coincides with a tick (alpha 0) paints the
    // previous sample, and renders between ticks blend toward the current one.
    bool interpolation = true;
    // Duplicate-present suppression for interpolated frames (game-loop.md section 3.2, #148). An
    // interpolated transform adds its painted box to damage only when a corner moved at least this
    // many *device* pixels since the last frame that damaged it; below that the image is the one
    // already on screen. It is a pixel distance, not an alpha fraction, because the same alpha is a
    // different distance at different tick rates. 0 disables suppression. It never wakes the loop.
    float interpolation_epsilon_px = 0.0625f;
    // Per-node paint cache (docs/design/dirty-rendering.md section 5.4): on by default, off makes
    // the context's cache null and the paint pass byte-identical to the pre-cache pipeline.
    bool paint_cache = true;
    // Retained layers (issue #617): unchanged masked/filtered/opacity subtrees composite from kept
    // pixels; full repaints only. Needs `paint_cache`.
    bool retain_layers = true;
    // Generic layer promotion (issue #967): opt-in for big clean containers without glass.
    bool promote_layers = false;
    paint::LayerPromotionConfig layer_promotion{};
    // Retained draw list per clean subtree (issue #476), sized by the runtime config key
    // `drawListCacheBudgetMb`; 0 turns it off and the output is unchanged (byte-identical).
    std::size_t draw_list_cache_bytes = 32u * 1024u * 1024u;
    // Glass cost limits (docs/specs/glass-v1.md sections 5 and 8), from the runtime config keys
    // `glassMaxBlurRadius` and `glassMaxBackdropArea`. They are carried into both the style sync
    // (the 3 sigma damage dependency) and the paint context (the emitted sigma / half-resolution
    // decision), so one pair of values bounds the effect everywhere.
    rendering::gpu::GlassLimits glass{};
    // Paint-pass culling (issue #487, docs/design/dirty-rendering.md section 6.8), from the runtime
    // config key `cullDraws`: partial plans clip to the plan's bounding box and full redraws cull
    // to the whole target; the full `paint_frame` overload (no plan) never culls.
    bool cull_paint = true;
};

// What one style sync last saw for a node (issue #701). `identity` is compared first (pointer
// test); the stored style is the fallback for a fresh block with identical values. `generation`
// stamps the last visit so `prune` can drop unvisited nodes without a seen set.
struct StyleBaseline {
    std::shared_ptr<const void> identity;
    style::ComputedStyle style;
    std::uint64_t generation = 0;
    bool opacity_present = false;
};

class FramePipeline {
public:
    FramePipeline(animation::AnimationRuntime& animations, runtime::RuntimeLoop& loop,
                  layout::DamageTracker& damage_tracker, rendering::DamageAccumulator& damage,
                  DirtyPass& dirty, FramePipelineConfig config = {});

    // Two-argument tick: advances the simulation and paints the authoritative state (no
    // interpolation). Use the alpha overload below when a render falls between ticks.
    FrameTick tick(Node& root, double dt);

    // Alpha-aware tick (`runtime::interpolation_alpha`). Alpha affects paint only; a clean
    // scene still idles. Out-of-range or non-finite values clamp to 0.
    FrameTick tick(Node& root, double dt, double alpha);

    // Copies z-index, transform and box-shadow reach from computed style onto the scene (see
    // paint::sync_scene_style). Call it after the caller's style/layout work and before
    // finish_frame(), so the paint/render dirtiness it raises reaches damage. It only runs when
    // `tick` reported style or layout work (or `force` is set); a steady frame costs nothing and
    // returns an all-zero result.
    //
    // This is also where transition and animation declarations become real (issue #271): the same
    // walk that copies style onto the scene starts the CSS transitions whose properties changed and
    // reconciles the running CSS animations against the style's `animation-*` list. Both are handed
    // to the animation runtime, which the next tick samples, so the values reach layout and paint
    // through the ordinary overlay path. The web of `docs/specs/stylesheet-property-status-v1.md`
    // section 8 lists the longhands as applied through these two calls.
    //
    // The transition diff keeps one `ComputedStyle` snapshot per node that declares a transition
    // (docs/design/animation-runtime/ section 9), so a stylesheet with no transitions pays a
    // parse per node and nothing else. `keyframes` is the compiled sheet's table; pass the empty
    // vector for a sheet without animations and the animation half becomes a no-op.
    paint::SceneStyleSyncResult sync_style(Node& root, paint::StyleProvider& styles,
                                           const FrameTick& tick, bool force = false) const;

    // Scoped variant (issue #735, slice B): visits only `roots` (+ glass ancestors). The caller
    // must prove every node outside `roots` kept style AND box (the layout-unchanged gate).
    // Bridge/interaction walks scope only after a whole walk with both process epochs holding;
    // `shape_proven` stands in for the structure epoch.
    paint::SceneStyleSyncResult sync_style_scoped(Node& root, paint::StyleProvider& styles,
                                                  std::span<const Node* const> roots,
                                                  const FrameTick& tick, bool force = false,
                                                  bool shape_proven = false) const;

    // The compiled sheet's `@keyframes`, for the animation half of `sync_style`. A pointer, not a
    // copy: the sheet outlives the pipeline (the host rebuilds the pipeline when it swaps sheets).
    // Null disables the animation half, which is what a test that only exercises transitions wants.
    void set_style_keyframes(const std::vector<style::KeyframeBlock>* keyframes) {
        style_keyframes_ = keyframes;
    }
    // A view-transition update restyles the scene inside its update callback: no `:entering` or
    // `:exiting` presence animation may start for that pass (element-transitions-v1 section 7).
    void set_suppress_presence(bool suppress) const noexcept;

    // Counters from the most recent `sync_style` (transitions and animations started or stopped);
    // refreshed by every call, so read it after `sync_style`.
    [[nodiscard]] const animation::StyleBridgeResult& style_bridge() const {
        return style_bridge_snapshot_;
    }

    // Samples the transitions and animations `sync_style` just started at their first (zero-time)
    // value. They start after this frame's tick, so without it the frame that applies a change
    // paints the destination style and the next one jumps back to the start (a one-frame flash).
    // With interpolation on it also captures paint samples and marks the targets dirt; with
    // interpolation off it still resamples the retained result so a layout transition can be laid
    // out at its from value (#1313, `refresh_layout_animation_samples`). A no-op when the last
    // `sync_style` started nothing. Call before `finish_frame`.
    void sample_started_animations(Node& root);

    // Layout animation (element-transitions-v1.md section 3.7), once per frame after the natural
    // layout round: starts position slides and size tweens; `animate` false lands at once.
    std::size_t observe_layout_motion(Node& root, paint::StyleProvider& styles, bool animate,
                                      bool size_animate = true);
    // Re-reads the layout-motion CSS overlay from the (zero-time) samples
    // `sample_started_animations` just produced, so a CSS layout transition that started this frame
    // is laid out at its from value instead of flashing the destination. Returns whether any node
    // is overlaid, i.e. whether the caller owes another layout round. Only a node whose style opts
    // into `layout-animation: size | all` (or an exiting presence node) is overlaid; every other
    // started layout-property animation keeps being ignored and reported, as section 3.7 specifies.
    [[nodiscard]] bool refresh_layout_animation_samples(Node& root);
    // True when the most recent tick or zero-time sample animates a layout property, so a started
    // transition may owe the layout-motion overlay a refresh (see above).
    [[nodiscard]] bool animation_affects_layout() const;
    // Size tweens: step by `dt` marking their nodes dirty (true when any); mark every pinned node.
    bool advance_layout_motion(Node& root, double dt);
    void mark_layout_motion_nodes(Node& root);
    [[nodiscard]] LayoutMotion& layout_motion() {
        return layout_motion_;
    }

    FrameRender finish_frame(Node& root);

    // Paints only when the last finish_frame() left a frame due (or `force`); read-only.
    FramePaint paint_frame(const Node& root, paint::StyleProvider& styles, paint::PaintSink& sink,
                           bool force = false) const;

    // Damage-clipped variant: paints only inside `plan`'s scissors; an empty partial plan
    // paints nothing even with `force` (issue #257).
    FramePaint paint_frame(const Node& root, paint::StyleProvider& styles, paint::PaintSink& sink,
                           const rendering::RedrawPlan& plan, bool force = false) const;

    // --- Per-node paint cache (docs/design/dirty-rendering.md section 5.4) ----------------------
    // The pipeline owns the cache (`FramePipelineConfig::paint_cache`) and passes it into both
    // paint_frame overloads; painting is its only reader and writer. The cache is keyed by node id
    // and stores one node's own sink calls, so one pipeline must paint one scene tree.
    //
    // Invalidation points. A record is replayed only while every input it was recorded under is
    // unchanged (see paint_cache.hpp), and a replay is byte-identical to re-emitting the node:
    //   - a node's own dirty flags are part of the lookup: a style/property change that marks the
    //     node re-records it, so no call is needed here for a normal property edit;
    //   - invalidate_paint_cache(): required whenever a node's computed style can change while its
    //     own dirty flags stay Clean - a rebuilt selector/style tree, a new stylesheet, theme or
    //     root-style generation, a swapped StyleProvider, or a restyle whose effect is inherited
    //     into clean descendants. AppHost calls it from begin_frame() on every style-tree rebuild
    //     (see HostFrame::style_rebuilt); a caller that swaps a style generation and cannot prove
    //     every affected node was marked must call it too;
    //   - a `PaintView` (interpolation) bypasses the cache instead of invalidating it: such a paint
    //     walks the uncached path and leaves the records alone, so they stay valid for the next
    //     non-interpolated paint of the same generation;
    //   - re-creating the pipeline (AppHost::resize does) drops the cache with it; a cold cache is
    //     always safe. Over-invalidating costs hit rate only, under-invalidating replays stale
    //     output, so any doubt resolves to an invalidate call.
    void invalidate_paint_cache();

    // The narrow form of the call above, for a restyle that patched the selector tree in place: a
    // node's computed style depends only on itself and its ancestors, so only the subtrees of the
    // restyled roots can have changed it while their own dirty flags stay Clean. Their records go,
    // and so does every retained draw list that contains one (the roots' ancestors). The records
    // of every other node stay, which is what lets a three-node edit repaint three nodes instead
    // of everything on screen. Retained layers are dropped wholesale, as in the full call.
    void invalidate_paint_cache_under(std::span<const Node* const> roots);

    // The `background-image` parse memo `paint_frame` hands to every paint. A driver that paints
    // through its own `PaintContext` borrows it, or it parses each painted node's value every
    // frame.
    [[nodiscard]] paint::BackgroundLayerCache* background_layer_cache() const {
        return &background_layers_;
    }
    // The media snapshot a responsive image's `<source media>` queries are evaluated against, and
    // the parse cache for them (#1299). The host routes this through the same writer as `@media`,
    // so a breakpoint, theme switch or DPR change re-selects a source with the cascade.
    void set_media_context(style::MediaContext media) {
        media_context_ = std::move(media);
    }
    [[nodiscard]] const style::MediaContext& media_context() const {
        return media_context_;
    }
    [[nodiscard]] paint::ImageMediaQueryCacheStats image_media_stats() const {
        return image_media_.stats();
    }
    [[nodiscard]] paint::ImageMediaQueryCache* image_media_cache() const {
        return &image_media_;
    }

    // Cumulative counters of the pipeline-owned cache. After a paint that re-recorded nothing,
    // `hits` equals the visible node count and the `recorded_draws` delta is zero. The returned
    // reference is owned by the pipeline and refreshed by every call; read it after paint_frame().
    [[nodiscard]] const paint::PaintCacheStats& paint_cache_stats() const;
    // Promotion policy counters (issue #967); all zero while `promote_layers` is off.
    [[nodiscard]] paint::LayerPromotionStats layer_promotion_stats() const;
    [[nodiscard]] paint::SubtreePaintCacheStats subtree_cache_stats() const;

    // True when the most recent finish_frame() reported should_render and tick() has not run since.
    [[nodiscard]] bool frame_due() const {
        return frame_due_;
    }

    // Paint-only view of the last two ticks' samples at the last alpha; empty when
    // interpolation is off or nothing older exists to blend from. paint_frame() applies it.
    [[nodiscard]] InterpolationPaintView interpolation_view() const;

    // Installs the per-window update scheduler (issue #5). Its wake hook is bound to the loop's
    // `request_frame()`, and every `tick()` flushes it first, so state set by setters, input
    // handlers or async completions is applied before animation, style and layout of that tick.
    // Pass nullptr to uninstall. The scheduler must outlive the pipeline or be uninstalled first.
    void set_update_scheduler(UpdateScheduler* scheduler);
    // ADR-139: runs the presence state machines after a style pass (their animations have just
    // started) and flushes a state change. True when a component scheduled an update, so the host
    // restyles/relayouts and calls again for a state that had no animations. False without a
    // scheduler or when nothing changed.
    [[nodiscard]] bool resolve_presence();
    [[nodiscard]] UpdateScheduler* update_scheduler() const {
        return scheduler_;
    }

    // Pipeline-owned spring runtime: ticked with the CSS runtime, merged into
    // `FrameTick::animation`, follows reduced motion.
    [[nodiscard]] animation::SpringRuntime& springs() {
        return springs_;
    }
    [[nodiscard]] const animation::SpringRuntime& springs() const {
        return springs_;
    }

    // Registers a borrowed host. Ticked once per tick(), after the animation/spring advances and
    // before dirty collection. Returns false if already registered (pointer identity).
    [[nodiscard]] bool add_tick_host(frame::TickHost& host);
    // Returns false if not registered. The caller must remove before the host is destroyed.
    [[nodiscard]] bool remove_tick_host(const frame::TickHost& host) noexcept;

    void set_interpolation(bool enabled) {
        config_.interpolation = enabled;
        if (!enabled) {
            previous_samples_.clear();
            current_samples_.clear();
            interpolated_valid_ = false;
        }
    }
    // Adaptive quality's effects position (#147): paint optional effects in their cheaper form.
    // The flag is part of the paint-cache key, so a flip re-records instead of replaying stale
    // commands; the caller still requests a repaint because pixels change.
    void set_reduce_effects(bool reduce) {
        reduce_effects_ = reduce;
    }
    [[nodiscard]] bool reduce_effects() const {
        return reduce_effects_;
    }
    // Direct content hook of hosted nodes (charts, #1112); borrowed, null clears. It paints
    // after every add_node_paint_hook() hook; the owner marks the node paint-dirty.
    void set_node_paint_hook(const paint::NodePaintHook* hook) {
        node_hook_mux_.set_direct(hook);
    }

    // Registers an additional borrowed content hook, painted in registration order before the
    // direct hook (see set_node_paint_hook). Returns false if already registered (pointer
    // identity). Like hosting any node, the owner marks the node paint-dirty when its content
    // changes; removing a hook before destroying it is the caller's responsibility.
    [[nodiscard]] bool add_node_paint_hook(paint::NodePaintHook& hook) {
        return node_hook_mux_.add(hook);
    }
    // Returns false if not registered.
    [[nodiscard]] bool remove_node_paint_hook(const paint::NodePaintHook& hook) noexcept {
        return node_hook_mux_.remove(hook);
    }
    // The effective hook every paint of this pipeline hands to its PaintContext, or null when none
    // is installed. Exposed so a driver that builds its own context (AppHost::paint_scene) forwards
    // exactly what paint_frame does.
    [[nodiscard]] const paint::NodePaintHook* effective_node_paint_hook() const noexcept {
        return node_hook_mux_.empty() ? nullptr : &node_hook_mux_;
    }
    // High-contrast themes ignore `backdrop-filter` (glass-v1 section 3.5); part of the
    // paint-cache key, so a flip re-records.
    void set_high_contrast(bool high_contrast) {
        high_contrast_ = high_contrast;
    }
    [[nodiscard]] bool high_contrast() const {
        return high_contrast_;
    }
    [[nodiscard]] bool interpolation() const {
        return config_.interpolation;
    }
    // The clamped alpha used by the most recent tick() (see the tick overloads).
    [[nodiscard]] double interpolation_alpha() const {
        return alpha_;
    }

    // Borrowed stage clock (P1); null (default) makes every duration 0.
    void set_stage_clock(const runtime::Clock* clock) noexcept {
        stage_clock_ = clock;
    }
    // Borrowed tracer; null (or stopped) makes every stage zone a null check.
    void set_trace_recorder(diagnostics::TraceRecorder* trace) noexcept {
        trace_ = trace;
    }

    // Pipeline-owned root-scroller timelines for `scroll()` animations (issue #1721 slice 2;
    // rule and lifetime proof in frame_scroll_timeline.hpp). Synced before every tick.
    [[nodiscard]] const animation::ScrollTimeline&
    root_scroll_timeline(animation::ScrollAxis axis) const noexcept {
        return axis == animation::ScrollAxis::X ? root_timelines_.x : root_timelines_.y;
    }
    [[nodiscard]] animation::ScrollTimelinePair root_scroll_timelines() const noexcept {
        return {&root_timelines_.x, &root_timelines_.y};
    }
    // The full binding the style bridge resolves `scroll()`/`view()` specs through (issue
    // #1721 slices 2-3): the root pair plus per-node view pairs, created on first ask by
    // `view_timeline_for` (the bridge's resolver) and synced before every tick. Mutable because
    // `sync_style` is const by contract (like the bridge state it feeds).
    [[nodiscard]] animation::TimelineBinding timeline_binding() const noexcept {
        animation::TimelineBinding binding;
        binding.scroll = root_scroll_timelines();
        return binding;
    }
    [[nodiscard]] const animation::ViewTimeline*
    view_timeline_for(std::uint64_t node_id, animation::ScrollAxis axis) const;
    // Creates (or returns) the node's view pair — the bridge resolver's body. Public so the
    // resolver thunk in frame_view_timeline.cpp and tests can reach it without a friend.
    [[nodiscard]] animation::ViewTimelinePair view_pair_for(std::uint64_t node_id);

private:
    FrameTick tick_impl(Node& root, double dt, double alpha, bool interpolate);
    // Samples the animations that just started at zero elapsed time and paints them there (the
    // body of `sample_started_animations`, shared with the layout motion observer).
    void sample_zero_time(Node& root);
    // Syncs the root-scroller timelines from the scene root's metrics (issue #1721 slice 2)
    // before the animation tick derives elapsed times from them. Floats only; resolves the
    // scroller once via the scroll registry, never a per-entry scene walk.
    void sync_scroll_timelines(Node& root);
    // Syncs every stored per-node view pair from its subject's geometry before the animation
    // tick derives elapsed times (issue #1721 slice 3). Nodes that no longer resolve are
    // stopped and pruned in the same pass; parked nodes freeze. Floats only; no scene walk
    // beyond the retained lookup over the stored ids plus an O(depth) ancestor walk per pair.
    void sync_view_timelines(Node& root);
    void tick_springs(Node& root, double dt, animation::AnimationTickResult& into);
    // Delivers the animation runtime's queued life-cycle events to its listeners and, bubbling, to
    // the scene nodes they name (animation_events.cpp). Returns the events delivered.
    std::size_t deliver_animation_events(Node& root);

    animation::AnimationRuntime* animations_ = nullptr;
    std::uint64_t animation_drops_reported_ = 0; // dropped_events() already added to the counter
    runtime::RuntimeLoop* loop_ = nullptr;
    layout::DamageTracker* damage_tracker_ = nullptr;
    rendering::DamageAccumulator* damage_ = nullptr;
    DirtyPass* dirty_ = nullptr;
    UpdateScheduler* scheduler_ = nullptr;
    // Borrowed content hosts ticked every frame (`tick_host.hpp`); the vector grows only at
    // registration, and registration order is tick order.
    std::vector<frame::TickHost*> tick_hosts_;
    animation::SpringRuntime springs_;
    void mark_layout_motion_ids(Node& root);
    void collect_layout_motion_css(Node& root); // part of `tick`
    LayoutMotion layout_motion_;
    std::vector<NodeId> motion_ids_; // retained scratch
    // Root-scroller timelines (issue #1721 slice 2; lifetime proof in the producer header).
    RootScrollTimelines root_timelines_;
    // Per-node view timelines (issue #1721 slice 3; lifetime proof in frame_view_timeline.hpp):
    // one stable heap pair per animated node, created on first bridge ask, pruned when the node
    // leaves the tree. Mutable for the const style-sync half, like the bridge state.
    mutable ViewTimelineStore view_timelines_;
    // Scratch ids for the per-frame view sync/prune, retained so a steady frame allocates
    // nothing once grown (the live set is sorted once per sync).
    mutable std::vector<std::uint64_t> view_live_ids_scratch_;
    FramePipelineConfig config_;
    bool frame_due_ = false;
    // Paint records for the tree this pipeline paints; mutable because painting is const.
    mutable paint::PaintCache paint_cache_;
    mutable paint::SubtreePaintCache subtree_cache_;
    // Folded into every retained-layer key; bumped when something the key and the dirty flags
    // cannot see may have changed: a style generation, or a frame with dirty nodes that was not
    // painted in full (a partial repaint cannot reach a layer's sink, so it cannot drop it).
    mutable std::uint64_t retain_epoch_ = 0;
    mutable paint::LayerPromotion layer_promotion_;
    mutable paint::PaintCacheStats paint_cache_stats_snapshot_;
    // Parsed `background-image` layer lists, keyed by style identity (issue #733 item 2). Mutable
    // and owned here for the same reason as the paint cache: it must outlive one frame for a
    // steady frame to stop re-parsing, and painting is const. A paint-cache hit never reaches the
    // gradient path, so this only serves the misses -- which is exactly where the parse was paid.
    mutable paint::BackgroundLayerCache background_layers_;
    // Media snapshot for responsive images and the parse cache for their `<source media>` queries
    // (#1299); mutable for the same reason as the paint cache, and read on the paint path only.
    style::MediaContext media_context_;
    mutable paint::ImageMediaQueryCache image_media_;
    // Wrapped-line layout cache for the paint text paths. Owned here for the same reason as the
    // background-layer cache: the cache is useless unless it outlives one frame, and the wrapped
    // path (including the wrap probe in text_wraps) otherwise re-measures and re-allocates its
    // line boxes on every paint of every text node. Keys carry the metrics-source id, so a face
    // change cannot serve stale lines.
    mutable paint::TextLayoutCache text_layout_cache_;
    PaintSamples previous_samples_;
    PaintSamples current_samples_;
    // The blend of the two for this tick, built once and borrowed by every paint view of the tick
    // (a render builds up to three views), so a steady animation allocates nothing for it.
    mutable PaintSamples interpolated_samples_;
    mutable bool interpolated_valid_ = false;
    // Computed-style -> transitions/animations (issue #271). Mutable because `sync_style` is const
    // by contract (it resolves style, it does not change the frame decision) but the bridge has to
    // retain a per-node style snapshot between style stages.
    // Last computed style per node, the `sync_style` diff baseline (dirty-rendering.md 4.1);
    // see `StyleBaseline` for the identity rule.
    mutable std::unordered_map<NodeId, StyleBaseline> previous_styles_;
    // Bumped once per style sync; a baseline entry whose stamp is older was not visited and is
    // pruned. Replaces a per-sync `unordered_set` of seen ids (issue #701).
    mutable std::uint64_t style_sync_generation_ = 0;
    // Scratch for one style sync, retained so its capacity survives the frame (issue #701).
    mutable std::vector<std::pair<NodeId, bool>> style_diff_changed_;
    mutable animation::StyleBridge style_bridge_state_;
    // What the scene and interaction syncs applied last, so an unchanged node is not redone.
    mutable style::SyncMemo scene_sync_memo_;
    mutable style::SyncMemo interaction_sync_memo_;
    mutable animation::StyleBridgeResult style_bridge_snapshot_;
    // The epochs at the last whole interaction/bridge walk; a scoped walk needs both unchanged.
    void note_whole_walk() const;
    mutable bool whole_walk_done_ = false;
    mutable std::uint64_t whole_walk_structure_epoch_ = 0;
    mutable std::uint64_t whole_walk_visibility_epoch_ = 0;
    const std::vector<style::KeyframeBlock>* style_keyframes_ = nullptr;
    mutable bool suppress_presence_ = false;
    // Painted corners (x0,y0..x3,y3, device px) of each transform-sampled node at the last frame
    // that added its box to damage; the reference the suppression distance is measured from.
    std::unordered_map<NodeId, std::array<float, 8>> last_damaged_corners_;
    // The sampled reach (left, top, right, bottom, local px) of each reach-sampled node at the
    // last frame that damaged it: the summed `box-shadow` + `text-shadow` + `filter` halo reach
    // (issues #1731 and #1738). A growing halo paints its new pixels and a shrinking one clears
    // its old ones, unioned with the synced outsets.
    mutable std::unordered_map<NodeId, std::array<float, 4>> last_shadow_samples_;
    // The ids one frame stage resolved this frame, as (id, node) pairs sorted by id (issue #735,
    // slice H). Retained so a steady frame reuses its capacity instead of allocating a map of the
    // whole tree; `node_lookup.hpp` owns the lookup over it.
    mutable detail::NodeLookupBuffer node_lookup_buffer_;
    // Scratch for `tick_springs` targets, retained so its capacity survives the frame.
    mutable std::vector<std::uint64_t> spring_targets_scratch_;
    // Registry snapshot for `sync_scroll_timelines` (issue #1721 slice 2), retained likewise.
    mutable std::vector<Node*> scroll_candidates_scratch_;
    // Retained tick results (P3): `tick_impl` ticks into these, so a steady frame allocates
    // nothing. Mutable for the const style-sync half. See `frame_types.hpp` for the borrow.
    mutable animation::AnimationTickResult current_animation_;
    // The springs' retained tick result, merged into `current_animation_` the same way.
    mutable animation::AnimationTickResult current_springs_;
    double alpha_ = 0.0;
    const runtime::Clock* stage_clock_ = nullptr; // borrowed; see set_stage_clock
    diagnostics::TraceRecorder* trace_ = nullptr; // borrowed; null costs one branch per zone
    bool interpolate_ = false;
    bool reduce_effects_ = false;
    // Registered hooks in add order plus the one direct hook, always painted last. Borrowed; see
    // paint_hook_mux.hpp for the order contract.
    paint::PaintHookMux node_hook_mux_;
    bool high_contrast_ = false;
};

} // namespace tessera::ui::frame
