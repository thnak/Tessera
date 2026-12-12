// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/damage.hpp"
#include "tessera/rendering/redraw_plan.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/animation/spring_runtime.hpp"
#include "tessera/ui/animation/style_bridge.hpp"
#include "tessera/ui/frame/tick_host.hpp"
#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/frame_lookup_buffer.hpp"
#include "tessera/ui/layout/damage_pass.hpp"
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
    // Per-node paint cache (docs/design/dirty-rendering.md section 5.4). On by default: the
    // pipeline owns one `paint::PaintCache` and passes it to both paint_frame overloads, so a
    // clean node's recorded sink calls are replayed instead of re-emitted. When false the context
    // gets a null cache and the paint pass is byte-identical to the pre-cache pipeline. Cache
    // limits stay at `PaintCacheConfig`'s defaults; this switch only enables or bypasses it.
    bool paint_cache = true;
    // Retained layers (issue #617, docs/design/gpu/offscreen-layers-retention.md): a masked,
    // filtered or isolated-opacity node whose subtree is unchanged is composited from pixels the
    // sink kept instead of being painted again. Only full repaints use it (a partial one goes
    // through a sink that cannot layer); needs `paint_cache`. False paints every layer fresh.
    bool retain_layers = true;
    // Generic layer promotion (issue #967, offscreen-layers-retention.md section 11): a clean, big,
    // expensive container with no glass inside is kept as a retained layer too, not only a masked,
    // filtered or faded one. Off by default: the measured full paint of a large tree is cheap, so
    // it is opt-in until a scene shows rasterization as the bottleneck. Needs `retain_layers`.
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
    // config key `cullDraws`: the same "CPU culling" concept as the renderer's quad cull, so one
    // key turns both stages off for a full-work comparison. On by default. When the redraw plan is
    // partial, the damage-clipped `paint_frame` overload hands the paint pass the bounding box of
    // the plan's scissors as `PaintContext::cull`, so nodes that cannot reach any painted pixel
    // skip style resolution and emission. A full-redraw plan culls to the whole target (issue
    // #257): its sink stays unclipped, and what it drops cannot reach a pixel of the target, so the
    // output inside the viewport is unchanged. The full `paint_frame` overload (no plan) never
    // culls.
    bool cull_paint = true;
};

struct FrameTick {
    animation::AnimationTickResult animation;
    bool needs_style = false;
    bool needs_layout = false;
};

// One observational duration bracket around a frame stage (the Phase 1 production timers,
// docs/design/perf-diagnostics-wiring.md). The pipeline brackets its own damage stage and the
// scopes compose with the host's style/layout bracket, so every nest is non-negative and every
// stage's sum is at most the frame total on a real clock. A null clock (the default for a directly
// constructed pipeline) or a ManualClock that never advances makes every duration exactly 0: the
// bracket never reads a wall clock itself, so deterministic tests see a field that was written
// with 0, never a flaky wall time.
class FrameStageTimer {
public:
    explicit FrameStageTimer(const runtime::Clock* clock) noexcept
        : clock_(clock) {
        if (clock_ != nullptr) {
            begin_ = clock_->now_seconds();
        }
    }

    // Milliseconds since construction, clamped to [0, ...): a clock that moved backwards or
    // disagreed with itself reports 0 instead of poisoning a diagnostics sum.
    [[nodiscard]] double elapsed_ms() const noexcept {
        if (clock_ == nullptr) {
            return 0.0;
        }
        const double elapsed = (clock_->now_seconds() - begin_) * 1000.0;
        return elapsed > 0.0 ? elapsed : 0.0;
    }

private:
    const runtime::Clock* clock_ = nullptr;
    double begin_ = 0.0;
};

struct FrameRender {
    layout::DamagePassResult damage;
    rendering::RedrawPlan redraw_plan;
    // Wall time `finish_frame` spent deriving damage and the redraw plan (its own bracket only,
    // not the host's style/layout half of the frame). 0 with no clock installed or a ManualClock
    // that never advanced; observational only - it never decides whether a frame paints.
    double damage_ms = 0.0;
    bool full_redraw = false;
    bool should_render = false;
    // Interpolated transform boxes left out of damage because they moved less than
    // `FramePipelineConfig::interpolation_epsilon_px` since they were last painted.
    std::size_t interpolation_suppressed = 0;
    // Glass nodes whose full box was added to damage because accumulated damage intersected their
    // 3 sigma dependency region (docs/specs/glass-v1.md section 7).
    std::size_t glass_dependencies = 0;
    // Filtered nodes whose whole region was added because accumulated damage touched their halo
    // (docs/design/gpu/offscreen-layers.md section 5d).
    std::size_t filter_dependencies = 0;
    // Blended nodes whose whole region was added because accumulated damage touched their box
    // (docs/design/gpu/offscreen-layers.md section 5.2g).
    std::size_t blend_dependencies = 0;
};

struct FramePaint {
    paint::PaintStats stats;
    // Wall time this paint pass took (including the context build and, on the clipped path, the
    // clip wrapper), 0 with no clock or a ManualClock that never advanced. Observational only.
    double paint_ms = 0.0;
    bool painted = false;
};

// What one style sync last saw for a node (issue #701): the style's identity (its shared entries
// block), the style itself, whether it carried an `opacity`, and the sync generation that last
// visited it.
//
// The identity is compared first because it is a pointer test: a restyle that kept its entries
// cannot have changed the effective style. The stored style is the fallback for a *new* block --
// `SceneStyleTree::begin_memo` drops the memo on a non-incremental restyle, so a recompute produces
// a fresh block even when the values are identical, and only a value comparison can tell those
// apart. Storing it costs one copy per node per *generation*, not per frame: the copy is refreshed
// only when the block actually moved.
//
// `generation` replaces a separate `seen_` set and its per-frame `prune()` walk: a node the pass
// did not visit keeps an older stamp, and `prune` erases only those. The set-plus-erase form
// allocated once per node per frame (601 nodes x 120 frames = 72,120 allocations, 89% of a
// layout-dirty frame) because the erase/reinsert cycle rebuilt the map nodes.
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

    // Alpha-aware tick. `alpha` is `runtime::interpolation_alpha` for the render about to happen:
    // the fraction of a fixed step elapsed since this tick. Passing it is what enables
    // interpolation for this frame, so the two-argument overload above never changes what a caller
    // painted before this seam existed. Alpha only affects paint; simulation, dirty domains and
    // damage are identical for any alpha, so a scene that is clean before the call stays clean and
    // still idles. Out-of-range or non-finite values clamp to 0.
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
    // (docs/design/animation-runtime.md section 9), so a stylesheet with no transitions pays a
    // parse per node and nothing else. `keyframes` is the compiled sheet's table; pass the empty
    // vector for a sheet without animations and the animation half becomes a no-op.
    paint::SceneStyleSyncResult sync_style(Node& root, paint::StyleProvider& styles,
                                           const FrameTick& tick, bool force = false) const;

    // Scoped variant (issue #735, slice B): the same sync, but it visits only `roots` and their
    // subtrees plus the ancestors that refold `glass_subtree`, instead of the whole tree. The
    // caller must be able to prove every node outside `roots` kept its style AND its box - which is
    // exactly what the layout-unchanged gate proves, so the host calls this only on a frame the
    // gate accepted. An empty `roots` is a no-op.
    //
    // The interaction sync and the transition/animation bridge walk only `roots` too, once a whole
    // walk has run and neither the scene's shape nor any node's `visible()` has changed since (the
    // two process-wide epochs): those walks skip invisible subtrees and keep per-node memos, so
    // those are the only two things besides a style change that could owe a node outside `roots`
    // anything. Until then, and after either epoch moves, they walk the whole tree.
    // `shape_proven` is the caller's word that every node added since the last whole walk is under
    // `roots` (the host's selector tree reconciled the child-list changes and the new subtrees are
    // restyle roots), which stands in for the structure epoch.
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

    // Counters from the most recent `sync_style` (transitions and animations started or stopped);
    // refreshed by every call, so read it after `sync_style`.
    [[nodiscard]] const animation::StyleBridgeResult& style_bridge() const {
        return style_bridge_snapshot_;
    }

    // Paints the transitions and animations `sync_style` just started at their first value. They
    // start after this frame's tick, so without it the frame that applies a change paints the
    // destination style and the next one jumps back to the start (a one-frame flash). Samples the
    // new entries at zero elapsed time and marks their targets paint-dirty; a no-op when the last
    // `sync_style` started nothing or interpolation is off. Call before `finish_frame`.
    void sample_started_animations(Node& root);

    FrameRender finish_frame(Node& root);

    // Paints the whole scene into `sink` only when the most recent finish_frame() decided the frame
    // is due (`FrameRender::should_render`), or when `force` is set. tick() clears the decision, so
    // paint after finish_frame(). The paint is full-frame: the redraw plan's damage scissors are
    // not applied yet (damage-clipped painting is a later slice). The scene is read-only here:
    // dirty flags, damage, and redraw planning are untouched, and painting twice in one frame is
    // allowed and deterministic.
    FramePaint paint_frame(const Node& root, paint::StyleProvider& styles, paint::PaintSink& sink,
                           bool force = false) const;

    // Damage-clipped variant: paints only the parts of the scene inside `plan`'s scissor regions.
    // A full-redraw plan forwards to the unclipped sink, so inside the target its commands are the
    // full paint above (its scissor list is ignored); with `cull_paint` the nodes that cannot reach
    // the target are skipped first (issue #257). An empty partial plan paints nothing, even
    // with `force`. A partial plan clips every command per region, in region order: a command fully
    // inside a region is unchanged, a partially covered one is trimmed to the intersection, and one
    // outside every region is dropped, so paint order is preserved. `FramePaint::stats` are the
    // pre-clip paint-pass counts. `force` still overrides the frame-due check for a non-empty plan.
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

    // The paint-only view for the samples of the last two ticks at the last alpha. Empty when
    // interpolation is disabled, when the last tick sampled no paint-visible property, or when the
    // render coincides with the first sample (nothing older to blend from). paint_frame() applies
    // it automatically; expose it for callers that paint through `paint::paint_scene` directly.
    [[nodiscard]] InterpolationPaintView interpolation_view() const;

    // Installs the per-window update scheduler (issue #5). Its wake hook is bound to the loop's
    // `request_frame()`, and every `tick()` flushes it first, so state set by setters, input
    // handlers or async completions is applied before animation, style and layout of that tick.
    // Pass nullptr to uninstall. The scheduler must outlive the pipeline or be uninstalled first.
    void set_update_scheduler(UpdateScheduler* scheduler);
    [[nodiscard]] UpdateScheduler* update_scheduler() const {
        return scheduler_;
    }

    // The pipeline-owned spring runtime for style-property springs (start/retarget through it).
    // Each tick advances it by the same dt as the CSS animation runtime, merges its samples into
    // `FrameTick::animation` (so dirty marking and paint interpolation treat them like any other
    // animation sample), requests a frame while a spring runs, drops springs whose node left the
    // tree, and follows the animation runtime's reduced-motion flag (springs snap to target).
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
    // Content hook of hosted nodes (charts, #1112); borrowed, null clears. Hosting a node changes
    // what its record holds, so the owner marks that node paint-dirty itself.
    //
    // This is the *direct* hook: it paints after every hook registered through
    // add_node_paint_hook(), so with nothing registered it behaves exactly as before that seam and
    // a single host keeps the deterministic, allocation-free path.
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
    // High-contrast themes ignore `backdrop-filter` entirely (glass-v1 section 3.5): the
    // stylesheet's opaque fallback shows and the paint pass emits no glass draws. It is
    // accessibility behaviour, not the adaptive-quality decision of section 8, so it is a separate
    // flag from `reduce_effects`. The flag is part of the paint-cache key, so a flip re-records
    // instead of replaying a recorded backdrop draw.
    void set_high_contrast(bool high_contrast) {
        high_contrast_ = high_contrast;
    }
    [[nodiscard]] bool high_contrast() const {
        return high_contrast_;
    }
    [[nodiscard]] bool interpolation() const {
        return config_.interpolation;
    }
    // The clamped alpha used by the most recent tick().
    [[nodiscard]] double interpolation_alpha() const {
        return alpha_;
    }

    // The clock the stage brackets read (Phase 1 production timers). Borrowed, like the update
    // scheduler: the caller must keep it alive. Null (the default) makes every stage duration 0,
    // so a directly constructed pipeline pays one null test per bracket and no clock read at all.
    // The host installs its RuntimeLoop's clock, so a ManualClock-driven test records 0 durations
    // deterministically while a SteadyClock window records real ones.
    void set_stage_clock(const runtime::Clock* clock) noexcept {
        stage_clock_ = clock;
    }
    [[nodiscard]] const runtime::Clock* stage_clock() const noexcept {
        return stage_clock_;
    }

private:
    FrameTick tick_impl(Node& root, double dt, double alpha, bool interpolate);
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
    // Last computed style per node, the baseline `sync_style` diffs against so a restyle that
    // changes only paint properties still plans a redraw (dirty-rendering.md section 4.1).
    //
    // The identity is stored beside the style (issue #701): comparing identities is a pointer test,
    // and the stored style is only re-copied when the identity actually moved. Comparing values
    // against a stored copy allocated once per node per frame, because `begin_memo` drops the memo
    // each generation, so a recomputed style is a different object every time even when it is
    // equal.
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
    // Painted corners (x0,y0..x3,y3, device px) of each transform-sampled node at the last frame
    // that added its box to damage; the reference the suppression distance is measured from.
    std::unordered_map<NodeId, std::array<float, 8>> last_damaged_corners_;
    // The ids one frame stage resolved this frame, as (id, node) pairs sorted by id (issue #735,
    // slice H). Retained so a steady frame reuses its capacity instead of allocating a map of the
    // whole tree; `node_lookup.hpp` owns the lookup over it.
    mutable detail::NodeLookupBuffer node_lookup_buffer_;
    // Scratch for the spring targets `tick_springs` resolves each tick, retained so its capacity
    // survives the frame instead of allocating a fresh vector (and re-deduping from empty) per
    // tick.
    mutable std::vector<std::uint64_t> spring_targets_scratch_;
    double alpha_ = 0.0;
    // Borrowed stage-timer clock (see set_stage_clock); null when nobody installed one.
    const runtime::Clock* stage_clock_ = nullptr;
    bool interpolate_ = false;
    bool reduce_effects_ = false;
    // Registered hooks in add order plus the one direct hook, always painted last. Borrowed; see
    // paint_hook_mux.hpp for the order contract.
    paint::PaintHookMux node_hook_mux_;
    bool high_contrast_ = false;
};

} // namespace tessera::ui::frame
