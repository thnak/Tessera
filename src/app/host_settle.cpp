// SPDX-License-Identifier: MIT
//
// The ADR-041 settle loop's host half (issue #693): the one restyle-and-layout sequence a frame and
// a settle round share, the publish-and-run step, and the two hooks the loop calls back through.
// Split out of `host.cpp`, which is at its size budget.

#include "host_impl.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node_scroll.hpp"
#include "tessera/ui/scene/style_mark_log.hpp"
#include "tessera/ui/scene_style/settle_style.hpp"

namespace tessera::app {

void AppHost::Impl::init_settle() {
    // The relayout hook is the frame's own restyle-and-layout sequence, and the wake hook asks the
    // runtime loop for the next tick. The round budget comes from the runtime config
    // (`layoutObservationMaxRounds`), clamped by the component.
    settle.set_max_rounds(static_cast<std::uint32_t>(config.layout_observation_max_rounds));
    settle.set_relayout(&Impl::settle_relayout, this);
    settle.set_wake(&Impl::settle_wake, this);
    settle.set_scheduler(scheduler);
}

// The one restyle-and-layout sequence (issue #693 decision 1). The frame and the settle loop's
// relayout hook both call it, so a settle round cannot do less than a frame: a hook that only
// re-laid-out would paint a stale style generation or replay a stale paint cache.
void AppHost::Impl::restyle_and_layout(ui::frame::FrameTick& tick,
                                       ui::paint::SceneStyleSyncResult& sync, bool& style_rebuilt) {
    bool incremental = false;
    bool layout_unchanged = false;
    {
        const diagnostics::TraceSpan style_trace(config.trace, "style",
                                                 diagnostics::TraceCategory::Style);
        incremental = prepare_style_tree();
        style_rebuilt = true;
        restyle_memo.begin(*provider, incremental);
        // The layout-unchanged gate (issue #735, slice A): when the restyle provably kept every
        // layout input, reuse the previous result instead of rebuilding the layout input and
        // hashing the tree. `restyled_layout_changed` recomputes only the restyled nodes, which is
        // the work the sync below would do anyway, so a declined gate costs nothing extra.
        last_restyle_incremental = incremental && tree != nullptr;
        ++restyle_count;
        layout_unchanged = this->layout_unchanged(incremental);
    }
    const bool scoped_after_layout = !layout_unchanged && scoped_sync_allowed(incremental);
    last_pass_layout_stable = layout_unchanged && incremental && tree != nullptr;
    if (layout_unchanged) {
        ++layout_gate_hits;
    } else {
        const diagnostics::TraceSpan layout_trace(config.trace, "layout",
                                                  diagnostics::TraceCategory::Layout);
        run_layout_pass(restyle_memo, incremental);
    }
    const diagnostics::TraceSpan style_sync_trace(config.trace, "style",
                                                  diagnostics::TraceCategory::Style);
    // Scoped sync (issue #735, slice B). The gate just proved that no box moved and that only the
    // restyled subtrees changed style, so a node outside them has nothing to re-apply. Without that
    // proof the whole tree is synced, which is the pre-slice-B behaviour.
    if (layout_unchanged && tree != nullptr) {
        sync = pipeline->sync_style_scoped(root, restyle_memo, tree->restyled_roots(), tick, true,
                                           incremental);
    } else if (scoped_after_layout) {
        // Layout ran, but only the restyled subtrees changed style and only the nodes whose box
        // size moved can owe the sync anything (the scene sync reads width/height and nothing else
        // from the box). Position-only moves and untouched siblings are skipped.
        sync_roots.assign(tree->restyled_roots().begin(), tree->restyled_roots().end());
        sync_roots.insert(sync_roots.end(), resized_nodes.begin(), resized_nodes.end());
        sync = pipeline->sync_style_scoped(root, restyle_memo, sync_roots, tick, true, incremental);
    } else {
        sync = pipeline->sync_style(root, restyle_memo, tick, true);
    }
    restyle_memo.end();
    // The paint cache key holds a node's own dirty flags, not its computed style, so a node that
    // stayed Clean can still resolve a different style now (an inherited value, a restyled root or
    // a new theme); replaying its record would paint the previous generation and differ from a
    // cold full paint. A rebuilt selector tree, or a sync that did not stay inside the restyled
    // subtrees, can touch any node, so every record goes. A tree patched in place (a node's style
    // depends only on itself and its ancestors) can only have changed the restyled subtrees and
    // the nodes whose box size moved, so only their records go (ADR-089).
    if (incremental && (layout_unchanged || scoped_after_layout)) {
        paint_roots.assign(tree->restyled_roots().begin(), tree->restyled_roots().end());
        paint_roots.insert(paint_roots.end(), tree->restyled_nodes().begin(),
                           tree->restyled_nodes().end());
        if (!layout_unchanged) {
            paint_roots.insert(paint_roots.end(), resized_nodes.begin(), resized_nodes.end());
        }
        pipeline->invalidate_paint_cache_under(paint_roots);
    } else {
        pipeline->invalidate_paint_cache();
    }
    style_tree_populated = true;
    ui::perf::bump(ui::perf::Counter::RestyleLayoutRound);
    if (tree != nullptr) {
        ui::perf::bump(ui::perf::Counter::StyleNodesResolved, tree->take_resolved());
        const ui::style::CompiledStyleSheet::ComputeStats compute = sheet.take_compute_stats();
        ui::perf::bump(ui::perf::Counter::StyleMatchRuns, compute.matches);
        ui::perf::bump(ui::perf::Counter::StyleMemoHit, compute.memo_hits);
    }
    pipeline->sample_started_animations(root);
    // A layout transition that started in this style pass has only an unanimated layout so far:
    // the frame's earlier pass used the tick before the change. Fold the zero-time sample into the
    // layout-motion CSS overlay and lay out once more, so an opted-in node shows its from size
    // instead of flashing the destination. Not opted in: `refresh` overlays nothing and no pass
    // runs (element-transitions-v1 section 3.7).
    if (!pipeline->style_bridge().ids.empty() && pipeline->refresh_layout_animation_samples(root)) {
        run_layout_pass(*provider, incremental);
    }
    // The tracker holds `Node*` and a REBUILT selector tree can change the shape, so the containers
    // are re-registered from this style pass (issue #693 decision 2). A restyle in place keeps the
    // tracker's entries, so a container remembers the size it was last styled at.
    ui::layout::register_containers(settle, root, *tree, sheet, !incremental);
}

void AppHost::Impl::publish_layout() {
    const std::size_t runs = layout_scheduler.layout_runs();
    if (runs == published_layout_runs && config.dpi_scale == published_dpi_scale) {
        return;
    }
    settle.publish(layout_scheduler.current(), config.dpi_scale);
    published_layout_runs = runs;
    published_dpi_scale = config.dpi_scale;
}

void AppHost::Impl::settle_layout() {
    // Publish the committed layout, then run the bounded settle loop. A stylesheet without
    // `@container` and a scene without observations return from `run` after one boolean test.
    publish_layout();
    const ui::layout::LayoutSettleResult result = settle.run();
    if (result.deferred) {
        // Correctness wins over idling: a stale size must not stay on screen, so the loop is woken
        // for the next tick (the helper already asked through its wake hook; this is the host's own
        // render-dirty mark, which the on-demand loop reads).
        loop.mark_render_dirty();
    }
}

void AppHost::Impl::layout_frame(HostFrame& frame, bool geometry_work) {
    // Record the nodes marked Style from here on, so that once a round has restyled the dirty part,
    // a later round of this frame restyles only what was marked since (see `style_marks_`).
    struct MarkLog {
        Impl& impl;
        std::vector<const ui::Node*>* previous;
        explicit MarkLog(Impl& i)
            : impl(i),
              previous(ui::set_style_mark_log(&i.style_marks_)) {
            impl.style_marks_active_ = true;
            impl.style_marks_.clear();
            impl.style_marks_valid_ = false;
        }
        MarkLog(const MarkLog&) = delete;
        MarkLog& operator=(const MarkLog&) = delete;
        ~MarkLog() {
            ui::set_style_mark_log(previous);
            impl.style_marks_active_ = false;
            impl.style_marks_valid_ = false;
        }
    } mark_log{*this};
    const auto restyle_and_layout_once = [this, &frame] {
        restyle_and_layout(frame.tick, frame.sync, frame.style_rebuilt);
        frame.layout = last_applied;
        settle_layout();
    };
    // A late attach, or an observation the depth rule deferred, has no layout work to ride on.
    observations_served = !geometry_work && settle.observers().owes_delivery();
    if (geometry_work) {
        restyle_and_layout_once();
    } else if (observations_served) {
        settle_layout();
    }
    // Virtual lists realize their rows from the committed layout (viewport, scroll offset, data): a
    // scroll that moved the window or a data change that added rows lands in THIS frame. A pass
    // that changed a window re-lays out, and the new rows' measures may move the next window, so
    // the loop is bounded; a spent budget asks for another frame instead of spinning.
    // `content-visibility` (ADR-087) joins the same loop: parking or waking a subtree is decided
    // against the committed layout and changes what the next round styles and lays out.
    dormancy.bind(sheet);
    // A layout or restyle marks its own domain and a scroll moves the epoch, so a frame with none
    // of them has nothing that could move a box into or out of a scrollport. Paint alone is not
    // enough: a spinner or a text change repaints without moving anything, and the walk visits
    // every node.
    constexpr ui::Dirty kWindowDirt = ui::Dirty::Style | ui::Dirty::Layout | ui::Dirty::Children;
    const std::uint64_t scroll_epoch = ui::scroll_offset_epoch();
    const bool window_dirt = geometry_work || ui::has_any(root.subtree_dirty(), kWindowDirt) ||
                             scroll_epoch != dormancy_scroll_epoch;
    // A hover restyles a few nodes and moves nothing: when the first pass kept every box, no
    // scrollport scrolled and no node was added or laid out, only the restyled nodes can change
    // their dormancy, so the walk visits those instead of every node (ADR-087). A later round, or a
    // virtual list that realized rows, has moved boxes and walks everything.
    bool first_round = true;
    const bool restyle_only =
        geometry_work && last_pass_layout_stable && scroll_epoch == dormancy_scroll_epoch &&
        !ui::has_any(root.subtree_dirty(), ui::Dirty::Layout | ui::Dirty::Children);
    const auto window_changed = [this, window_dirt, scroll_epoch, restyle_only, &first_round] {
        const bool scheduler_changed = scheduler != nullptr && scheduler->sync_layout();
        bool changed = scheduler_changed;
        if (dormancy.enabled() && window_dirt) {
            const bool scoped = restyle_only && first_round && !scheduler_changed;
            // What the restyle just before this pass touched: nothing after a scroll, the patched
            // tree's sets after one restyle, and unknown after a rebuilt tree (every row may have
            // changed).
            // Exactly one restyle since the last pass leaves its sets exact; more than one leaves
            // only the latest in the tree, so nothing is claimed.
            ui::frame::Dormancy::RestyleScope restyled;
            const std::uint64_t since = restyle_count - dormancy_restyle_seen;
            if (since == 0) {
                restyled.known = true;
            } else if (since == 1 && last_restyle_incremental && tree != nullptr) {
                restyled.known = true;
                restyled.roots = tree->restyled_roots();
                restyled.nodes = tree->restyled_nodes();
            }
            dormancy_restyle_seen = restyle_count;
            const ui::frame::Dormancy::Result result =
                scoped ? dormancy.update_scoped(root, *provider, root.bounds(),
                                                tree->restyled_roots(), tree->restyled_nodes())
                       : dormancy.update(root, *provider, root.bounds(), restyled);
            changed = result.changed() || changed;
            dormancy_scroll_epoch = scroll_epoch;
        }
        first_round = false;
        return changed;
    };
    constexpr int kVirtualSyncRounds = 4;
    for (int round = 0; round < kVirtualSyncRounds && window_changed(); ++round) {
        restyle_and_layout_once();
        // A row that woke above the viewport came out a different height than its placeholder: the
        // scroller moves with it so the rows in view stay put (ADR-087 Amendment 2). A scroller
        // with `overflow-anchor: auto` was already held by the layout apply (#1861) and is skipped.
        if (dormancy.enabled()) {
            (void)dormancy.anchor_woken();
        }
        if (round + 1 == kVirtualSyncRounds) {
            loop.mark_render_dirty();
        }
    }
}

void AppHost::Impl::settle_relayout(void* context) {
    auto* self = static_cast<Impl*>(context);
    // The relayout hook runs inside the settle loop, so it must not re-enter the loop: it does the
    // frame's restyle-and-layout and publishes, and the loop continues with the next round.
    ui::frame::FrameTick tick;
    ui::paint::SceneStyleSyncResult sync;
    bool style_rebuilt = false;
    self->restyle_and_layout(tick, sync, style_rebuilt);
    self->publish_layout();
}

void AppHost::Impl::settle_wake(void* context) {
    static_cast<Impl*>(context)->loop.request_frame();
}

} // namespace tessera::app
