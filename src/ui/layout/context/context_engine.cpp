// SPDX-License-Identifier: MIT
//
// The bridge from a public `LayoutInput` tree into `LayoutTree` and back to `LayoutResult`. It
// reproduces the root-page adjustments and box collection of the old engine (layout_cold /
// layout_retained) so the contexts can be checked against the committed parity snapshots.

#include "context/block_context.hpp"
#include "context/context_engine.hpp"
#include "context/context_engine_boxes.hpp"
#include "context/context_engine_internal.hpp"
#include "context/flex_internal.hpp"
#include "context/grid_context.hpp"
#include "context/grid_lanes_context.hpp"
#include "context/layout_tree.hpp"
#include "context/leaf_context.hpp"
#include "context/style_math.hpp"
#include "context/table_context.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace tessera::ui::layout::ctx {

namespace {

using style_math::is_defined;
using style_math::is_undefined;
using style_math::kUndefined;

ContextInput root_input_for(const ResolvedStyle& style, const LayoutViewport& viewport,
                            float owner_width, float owner_height) {
    ContextInput input;
    input.mode = RunMode::PerformLayout;
    if (is_defined(owner_width)) {
        input.parent_size.width = owner_width;
    }
    if (is_defined(owner_height)) {
        input.parent_size.height = owner_height;
    }
    const float margin_row = style_math::margin_for_axis(style, FlexDirection::Row, owner_width);

    // Width: the top-level `calculateLayout` rule.
    if (style_math::has_definite_length(style, style_math::Dimension::Width, owner_width)) {
        input.known.width = style_math::resolved_dimension(style, style_math::Dimension::Width,
                                                           owner_width, owner_width);
        input.avail.width = AvailableSpace::definite(std::max(0.0f, *input.known.width));
    } else {
        const float max_width = style_math::resolved_max_dimension(
            style, style_math::Dimension::Width, owner_width, owner_width);
        if (is_defined(max_width)) {
            input.avail.width = AvailableSpace::definite(max_width);
        } else if (is_defined(owner_width)) {
            input.known.width = owner_width - margin_row;
            input.avail.width = AvailableSpace::definite(std::max(0.0f, owner_width));
        } else {
            input.avail.width = AvailableSpace::max_content();
        }
    }
    // Height: the page passes the viewport height as undefined (`layout_cold` uses YGUndefined).
    const float height_reference = owner_height;
    if (style_math::has_definite_length(style, style_math::Dimension::Height, height_reference)) {
        input.known.height = style_math::resolved_dimension(style, style_math::Dimension::Height,
                                                            height_reference, owner_width);
        input.avail.height = AvailableSpace::definite(std::max(0.0f, *input.known.height));
    } else {
        const float max_height = style_math::resolved_max_dimension(
            style, style_math::Dimension::Height, height_reference, owner_width);
        if (is_defined(max_height)) {
            input.avail.height = AvailableSpace::definite(max_height);
        } else {
            input.avail.height = AvailableSpace::max_content();
        }
    }
    (void)viewport;
    return input;
}

float root_auto_margin_offset(const ResolvedStyle& style, float viewport_width, float root_width) {
    const bool auto_left = style.margin.left.is_auto();
    const bool auto_right = style.margin.right.is_auto();
    const float free = std::max(0.0f, viewport_width - root_width);
    if (auto_left) {
        return auto_right ? free / 2.0f : free;
    }
    return 0.0f;
}

// Publishes one pass's per-context work as the process-wide layout counters (ADR-143 section 13,
// the rename of the four old per-node counters) and resets them, so the fields stay a pass's work
// instead of a lifetime total a long-running app could wrap.
void flush_pass_counters(LayoutTree& tree) {
    const ContextCounters pass = tree.counters();
    const std::uint32_t computed = pass.total(pass.computed);
    const std::uint32_t measured = pass.total(pass.measured);
    const std::uint32_t hits = pass.total(pass.cache_hit);
    if (computed != 0) {
        perf::bump(perf::Counter::LayoutComputed, computed);
    }
    if (measured != 0) {
        perf::bump(perf::Counter::LayoutMeasured, measured);
    }
    if (hits != 0) {
        perf::bump(perf::Counter::LayoutCacheHit, hits);
    }
    if (pass.dispatched != 0) {
        perf::bump(perf::Counter::LayoutDispatched, pass.dispatched);
    }
    tree.counters().reset();
}

} // namespace

ContextEngine::ContextEngine(text::TextMeasureCache& cache)
    : cache_(&cache) {
    reset_tree();
}

ContextEngine::~ContextEngine() = default;

void ContextEngine::reset_tree() {
    tree_ = std::make_unique<LayoutTree>();
    style_memo_.clear();
    primed_ = false;
    tree_->set_context(ContextKind::Block, &compute_block);
    tree_->set_context(ContextKind::Flex, &flex_detail::compute_flex);
    tree_->set_context(ContextKind::Grid, &compute_grid);
    tree_->set_context(ContextKind::GridLanes, &compute_grid_lanes);
    tree_->set_context(ContextKind::Table, &compute_table);
    tree_->set_context(ContextKind::Leaf, &compute_leaf);
    tree_->set_keep_fn(ContextKind::Block, &can_keep_clean_children);
    tree_->set_keep_fn(ContextKind::Flex, &flex_detail::can_keep_clean_children);
    tree_->set_keep_fn(ContextKind::Grid, &can_keep_grid_children);
    tree_->set_text_cache(cache_);
    // The previous result (if any) was built on a different store: it is no base for a patch.
    last_token_ = 0;
}

ContextCounters& ContextEngine::counters() noexcept {
    return tree_->counters();
}

const ContextCounters& ContextEngine::counters() const noexcept {
    return tree_->counters();
}

LayoutStoreStats ContextEngine::stats() const {
    return LayoutStoreStats{tree_->node_count(), peak_nodes_, sizeof(LayoutNode)};
}

LayoutResult ContextEngine::layout(const LayoutInput& root, const LayoutViewport& viewport) {
    reset_tree();
    pass_ = 0;
    LayoutResult result;
    sync_and_lay_out(result, root, viewport);
    return result;
}

void ContextEngine::layout_update(LayoutResult& result, const LayoutInput& root,
                                  const LayoutViewport& viewport) {
    sync_and_lay_out(result, root, viewport);
}

namespace {

const LayoutInput* find_input(const LayoutInput& root, std::uint64_t id) {
    if (root.id == id) {
        return &root;
    }
    for (const LayoutInput& child : root.children) {
        if (const LayoutInput* const found = find_input(child, id)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

LayoutResult ContextEngine::layout_subtree(const LayoutInput& root, std::uint64_t id,
                                           const LayoutViewport& viewport) {
    const LayoutInput* const sub = find_input(root, id);
    if (sub == nullptr) {
        return {};
    }
    ContextEngine isolated(*cache_);
    return isolated.layout(*sub, viewport);
}

void ContextEngine::sync_and_lay_out(LayoutResult& result, const LayoutInput& root_input,
                                     const LayoutViewport& viewport) {
    // The memo lives for one pass: a scene's distinct computed styles are bounded, and a style
    // edited every frame cannot grow it without bound. Its bucket storage is reused, so a steady
    // frame allocates nothing.
    style_memo_.clear();
    // Grid track lengths in viewport units resolve against this; unchanged between passes is a
    // no-op.
    tree_->set_viewport(Size{viewport.width, viewport.height});
    // A different root id is a different tree: reusing the store would leave the old root and its
    // subtree behind as orphans (the old engine tree rebuilt in this case too).
    if (tree_->root() != nullptr && tree_->root()->id != root_input.id) {
        reset_tree();
    }
    const bool same_viewport = primed_ && last_viewport_.width == viewport.width &&
                               last_viewport_.height == viewport.height &&
                               last_viewport_.dpi_scale == viewport.dpi_scale &&
                               last_viewport_.font_size == viewport.font_size;
    primed_ = true;
    last_viewport_ = viewport;
    LayoutNode* root = nullptr;
    for (int attempt = 0; attempt < 2 && root == nullptr; ++attempt) {
        ++pass_;
        sync_children_scratch_.clear();
        SyncScope scope{*tree_, root_input,    viewport,     pass_,
                        false,  same_viewport, &style_memo_, &sync_children_scratch_};
        root = sync_input(scope);
        if (scope.failed) {
            root = nullptr;
            reset_tree();
        }
    }
    if (root == nullptr) {
        result.boxes.clear();
        result.changed.clear();
        result.subtree_boxes.clear();
        result.changed_all = true;
        last_token_ = 0;
        flush_pass_counters(*tree_);
        return;
    }
    tree_->set_root(root);

    const bool page = viewport.width >= 0.0f && viewport.height >= 0.0f;
    const float owner_width = viewport.width < 0.0f ? kUndefined : viewport.width;
    const float owner_height = kUndefined; // page: layout_cold passes YGUndefined for height

    const ContextInput root_input_value =
        root_input_for(root->style, viewport, owner_width, owner_height);
    const ContextOutput out = compute_child_layout(*tree_, *root, root_input_value);
    root->calc_width = out.size.width;
    root->calc_height = out.size.height;
    flex_detail::set_initial_position(*root, root->style.direction, owner_width, owner_height);
    root->layout.position = Point{root->pos_left, root->pos_top};
    const float origin_x =
        page ? root_auto_margin_offset(root->style, viewport.width, root->layout.size.width) : 0.0f;

    const std::uint64_t generation = cache_->generation();
    const bool recompute_fits = generation != fit_generation_;
    fit_generation_ = generation;

    const std::size_t live = tree_->node_count();
    if (live > peak_nodes_) {
        peak_nodes_ = live;
    }

    // The incremental contract (LayoutResult): a result this engine wrote last (token equal) is
    // the base. A pass that touched only part of the tree patches its boxes in place and reuses
    // every clean subtree (ADR-143 section 13); a structural change, a text-cache generation
    // change, or an unpatched node falls back to the full pre-order walk. The full walk's diff
    // matches boxes by position when the order held and by id across a structural change, so a
    // surviving box whose values did not move is never listed.
    const bool base = result.token != 0 && result.token == last_token_;
    const bool can_patch = base && !recompute_fits && result.boxes.size() == live &&
                           result.subtree_boxes.size() == result.boxes.size() &&
                           !result.boxes.empty() && result.boxes.front().id == root->id;
    bool patched = false;
    if (can_patch) {
        result.changed.clear();
        patched = patch_boxes(*root, root_input, origin_x, 0.0f, *cache_, result.boxes,
                              result.subtree_boxes, result.changed);
    }
    if (patched) {
        result.changed_all = false;
    } else {
        boxes_scratch_.clear();
        subtree_scratch_.clear();
        collect_boxes(*root, root_input, origin_x, 0.0f, *cache_, recompute_fits, boxes_scratch_,
                      subtree_scratch_);
        if (base && !can_patch) {
            diff_boxes(result.boxes, boxes_scratch_, result.changed, old_order_scratch_);
            result.changed_all = false;
        } else {
            // A result this engine did not write, one it rebuilt, or one a failed patch touched:
            // it gets a fresh token and lists every box. The caller compares the token it applied
            // against this one to know whether the incremental base is still the result it holds.
            result.changed.clear();
            result.changed_all = true;
            result.token = next_token_++;
        }
        result.boxes.swap(boxes_scratch_);
        result.subtree_boxes.swap(subtree_scratch_);
    }
    last_token_ = result.token;

    // The pool policy (ADR-143 section 6.1): once per pass, pack the surviving nodes into the
    // lowest chunks and hand back the excess. Both are cheap when the pool is dense.
    tree_->compact();
    tree_->trim();

    flush_pass_counters(*tree_);
}

LayoutResult layout_with_contexts(const LayoutInput& root, const LayoutViewport& viewport,
                                  text::TextMeasureCache& cache) {
    ContextEngine engine(cache);
    return engine.layout(root, viewport);
}

} // namespace tessera::ui::layout::ctx
