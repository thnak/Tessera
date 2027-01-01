// SPDX-License-Identifier: MIT
//
// The selector tree's reuse rule for AppHost::Impl (issue #711). Split out of host.cpp, which is at
// its size budget.

#include "host_impl.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"
#include "tessera/ui/scene/style_mark_log.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"
#include "tessera/ui/scene_style/settle_style.hpp"

#include <utility>

namespace tessera::app {

namespace {

// The topmost Style-dirty nodes: a dirty node restyles its whole subtree, so what lies below it is
// not visited again.
void restyle_dirty_subtrees(const ui::Node& node, ui::style::SceneStyleTree& tree) {
    if (ui::has_flag(node.dirty(), ui::Dirty::Style)) {
        tree.restyle_subtree(node);
        return;
    }
    for (const auto& child : node.live_children()) {
        if (ui::has_flag(child->subtree_dirty(), ui::Dirty::Style)) {
            restyle_dirty_subtrees(*child, tree);
        }
    }
}

} // namespace

// A theme or sheet generation change: every node can resolve different tokens through inheritance,
// so the whole subtree is marked and the style tree and paint cache are rebuilt. The caller
// chooses whether layout is marked: a stylesheet can change any property, while a theme switch
// only changes tokens (a token used by a layout property still re-resolves because begin_frame()
// runs the layout pass whenever style work is due). Before the first frame the rebuild waits for
// the first reader, so startup's registrations resolve together.
void AppHost::Impl::apply_style_generation(ui::Dirty dirty_mask) {
    cascade_stale = true;
    pipeline->invalidate_paint_cache(); // nothing paints before `ensure_cascade` has run
    if (frames_started) {
        ensure_cascade();
    }
    detail::mark_subtree(root, dirty_mask);
    loop.mark_render_dirty();
}

void AppHost::Impl::ensure_cascade() {
    if (!cascade_stale) {
        return;
    }
    rebuild_cascade();
    cascade_stale = false; // after the rebuild: one that threw is retried by the next reader
    pipeline->set_style_keyframes(&sheet.keyframes());
    animations.set_property_registrations(&sheet.property_registrations());
    rebuild_style_tree();
}

void AppHost::Impl::rebuild_style_tree() {
    // Attaching/removing children invalidates the captured tree (SceneStyleTree), and the
    // provider borrows it, so both are recreated together.
    tree = std::make_unique<ui::style::SceneStyleTree>(root);
    tree->set_viewport(config.width, config.height);
    // Before anything computes a style: a `cq*` value resolved without the published sizes would be
    // cached at its fallback, and no container that kept its size ever restyles it.
    ui::layout::install_container_source(settle, *tree);
    for (const StyleAttachment& attachment : attachments) {
        tree->attach_sheet(*attachment.root, attachment.sheet, attachment.kind);
    }
    provider = std::make_unique<ui::paint::SceneStyleProvider>(sheet, *tree);
    provider_view = provider.get();
    style_tree_populated = false;
    ui::perf::bump(ui::perf::Counter::StyleTreeRebuild);
}

bool AppHost::Impl::prepare_style_tree() {
    // Rows detached and reinserted so far kept their style; from here the tree is brought up to
    // date.
    ui::forget_detached_children();
    // Bound before the first restyle, so a scene built in one go can be parked while it is styled.
    dormancy.bind(sheet);
    const bool root_restyle = std::exchange(root_restyle_pending_, false);
    const bool populated = style_tree_populated && tree != nullptr;
    // Whether the scene's shape moved since the tree was captured. The layout gates read this, not
    // the tree's epoch, because a reconcile below brings the tree's epoch up to date while the
    // layout input, the retained layout and the bridges are still behind.
    style_shape_changed =
        !populated || tree->built_for_structure_epoch() != ui::scene_structure_epoch();
    bool reusable = populated && sheet.subtree_local();
    if (reusable && style_shape_changed) {
        // A child-list change in a sheet whose rules stay inside a subtree only adds or retires
        // nodes; the rest of the tree keeps its slots and styles. `@container` rules keep node
        // pointers in the settle loop's tracker, which only a rebuild re-registers.
        reusable = !sheet.has_container_queries() &&
                   ui::has_flag(root.subtree_dirty(), ui::Dirty::Children) && tree->reconcile(root);
    }
    if (reusable && style_shape_changed && dormancy.enabled() &&
        dormancy.park_unplaced(root, *provider) != 0) {
        // Nodes a list just built park before they are styled (ADR-087); the tree forgets the
        // children they hid.
        reusable = tree->reconcile(root);
    }
    if (!reusable) {
        rebuild_style_tree();
        // The park decision reads each node's mode once, through the memo of the fresh tree:
        // without one every read cascades the whole ancestor chain again.
        std::size_t born_parked = 0;
        if (dormancy.enabled()) {
            provider->begin_restyle(false);
            born_parked = dormancy.park_unplaced(root, *provider);
            provider->end_restyle();
        }
        if (born_parked != 0) {
            // Born parked (ADR-087, docs/design/born-parked-rows.md): the first capture only
            // served to read each `content-visibility` node's mode. A row that was never laid out
            // parks now, and the tree is captured again without what it hides, so a scene built in
            // one go (the first frame, a page switch) styles, lays out and retains the row shells
            // only. `update` wakes the ones inside the scrollport after layout.
            provider.reset();
            provider_view = nullptr;
            tree.reset();
            rebuild_style_tree();
        }
        style_shape_changed = true;
        // A rebuilt tree restyles every node, so whatever was marked is consumed.
        style_marks_.clear();
        style_marks_valid_ = style_marks_active_;
        return false;
    }
    // The gate's "did this restyle move a box?" answer describes one round, so the record starts
    // empty here (issue #735, slice A).
    tree->clear_restyled();
    if (root_restyle) {
        tree->restyle_node(root);
    }
    if (style_marks_valid_) {
        // An earlier round of this frame restyled everything that was Style-dirty then.
        tree->restyle_marked(style_marks_);
    } else if (ui::has_flag(root.subtree_dirty(), ui::Dirty::Style)) {
        restyle_dirty_subtrees(root, *tree);
    }
    style_marks_.clear();
    style_marks_valid_ = style_marks_active_;
    return true;
}

} // namespace tessera::app
