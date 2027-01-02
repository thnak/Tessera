// SPDX-License-Identifier: MIT

// Geometry half of `ui::Node` (docs/architecture/god-type-audit-v1.md section 3.1, slice 1): the
// box, its span-bounds override, the local transform, the stacking index, paint outsets, the glass
// paint payload, and everything that derives world space from them (world_transform,
// content_transform, world_bounds, hit_test, hit_test_deep).
//
// `hit_test_deep` stays in this TU rather than becoming a virtual or a free function: it is the
// mouse-move hot path, and the audit records that the call it already pays must not grow.

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/z_order.hpp"
#include "wide_table.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tessera::ui {
namespace {

bool same_rect(const rhi::Rect& lhs, const rhi::Rect& rhs) {
    return lhs.x == rhs.x && lhs.y == rhs.y && lhs.width == rhs.width && lhs.height == rhs.height;
}

} // namespace

void NodeGeometryApi::set_used_content_size(float width, float height) {
    Node& self = node();
    NodeIdentity& identity = self.parts_->identity();
    if (identity.used_content_width == width && identity.used_content_height == height) {
        return;
    }
    identity.used_content_width = width;
    identity.used_content_height = height;
    // A percent padding-right/bottom can change this with the border box unchanged.
    self.mark_dirty(Dirty::Paint | Dirty::Render);
}

void NodeGeometryApi::set_used_content_origin(float left, float top) {
    Node& self = node();
    NodeIdentity& identity = self.parts_->identity();
    if (identity.used_content_left == left && identity.used_content_top == top) {
        return;
    }
    identity.used_content_left = left;
    identity.used_content_top = top;
    self.mark_dirty(Dirty::Paint | Dirty::Render);
}

void NodeGeometryApi::set_text_fits_box(bool fits) {
    Node& self = node();
    if (self.hints_.text_fits_box() == fits) {
        return;
    }
    self.hints_.set_text_fits_box(fits);
    // A layout fact, not a paint-visible mutation, so it marks no dirty domain - but it decides
    // whether this node's text payload is bounded, which the cached subtree box relies on.
    invalidate_subtree_paint_bounds();
}

void NodeGeometryApi::set_clip_shape(NodeClip shape) {
    Node& self = node();
    // Not write_slot: its probe pass would move `shape` before the real store runs.
    bool changed = false;
    if (NodeClip* stored = self.parts_->find<NodeClip>()) {
        changed = !stored->same_shape(shape);
        if (changed) {
            *stored = std::move(shape);
        }
    } else if (!shape.is_none()) {
        self.slot<NodeClip>() = std::move(shape);
        changed = true;
    }
    // Clearing (NodeClip{}) on a node without the slot stores nothing and stays clean.
    if (changed) {
        // Hit-test-visible only: paint already clips by the computed style, and layout is
        // unaffected (issue #615).
        self.mark_dirty(Dirty::Paint | Dirty::Render);
    }
}

bool NodeGeometryApi::has_clip_shape() const {
    const NodeClip* stored = node().parts_->find<NodeClip>();
    return stored != nullptr && !stored->is_none();
}

const NodeClip& NodeGeometryApi::clip_shape() const {
    return node().peek<NodeClip>();
}

void NodeGeometryApi::set_bounds(const rhi::Rect& bounds) {
    Node& self = node();
    rhi::Rect next = bounds;
    // A sticky node is given its flow box and keeps its shift (sticky.cpp).
    next.x += self.sticky_shift_x();
    next.y += self.sticky_shift_y();
    if (same_rect(self.bounds_, next)) {
        return;
    }
    self.bounds_ = next;
    self.mark_dirty(Dirty::Paint | Dirty::Render);
    // Insets are stored relative to the box; a smaller box can make them exceed it, and the new
    // viewport can lower the maximum offset. Re-clamping the offset raises its own damage when it
    // moves.
    if (NodeScroll* scroll = self.parts_->find<NodeScroll>()) {
        scroll->reclamp_insets(self.bounds_.width, self.bounds_.height);
        self.set_scroll_offset(scroll->scroll_x(), scroll->scroll_y());
    }
}

void NodeGeometryApi::set_span_bounds(const rhi::Rect& bounds) const {
    const Node& self = node();
    // Derivable paint data, not a layout box: no dirty marks and no scrollport/offset side effects.
    // `const` (issue #733 item 4) because the paint pass derives it through a const scene; the
    // fields it writes are `mutable` for the same reason the subtree box cache is.
    if (!same_rect(self.bounds_, bounds)) {
        self.bounds_ = bounds;
        // The one geometry write that marks no dirty domain, so the cached subtree box (issue #735)
        // must be cleared here explicitly: `bounds_` is part of it.
        invalidate_subtree_paint_bounds();
    }
}

void NodeGeometryApi::set_transform(const rhi::Mat3& transform) {
    Node& self = node();
    const bool changed = self.write_slot<NodePlacement>(
        [&](NodePlacement& placement) { return placement.set_transform(transform); });
    if (!changed) {
        return;
    }
    self.hints_.set_has_transform(!self.peek<NodePlacement>().transform_is_identity());
    self.mark_dirty(Dirty::Paint | Dirty::Render);
}

void NodeGeometryApi::set_z_index(int z_index) {
    Node& self = node();
    const bool changed = self.write_slot<NodePlacement>(
        [&](NodePlacement& placement) { return placement.set_z_index(z_index); });
    if (!changed) {
        return;
    }
    self.hints_.set_has_z_index(z_index != 0 || self.peek<NodePlacement>().sticky());
    self.mark_dirty(Dirty::Paint | Dirty::Render);
}

void NodeGeometryApi::set_paint_outsets(const PaintOutsets& outsets) {
    Node& self = node();
    if (self.write_slot<NodeDecor>(
            [&](NodeDecor& decor) { return decor.paint.set_outsets(outsets); })) {
        self.mark_dirty(Dirty::Paint | Dirty::Render);
    }
}

void NodeGeometryApi::set_glass_blur_sigma(float sigma) {
    Node& self = node();
    if (self.write_slot<NodeDecor>(
            [&](NodeDecor& decor) { return decor.paint.set_glass_blur_sigma(sigma); })) {
        // Paint-visible: the emitted sigma changes and damage must cover the new dependency region.
        // Layout and hit testing are unaffected (glass is paint only, glass-v1 section 3.4).
        self.mark_dirty(Dirty::Paint | Dirty::Render);
    }
}

void NodeGeometryApi::set_filter_reach(float reach) {
    Node& self = node();
    if (self.write_slot<NodeDecor>(
            [&](NodeDecor& decor) { return decor.paint.set_filter_reach(reach); })) {
        // Paint-visible: the filter's halo moves the node's painted box (the subtree box cache is
        // cleared by the mark) and damage must cover the new dependency region.
        self.mark_dirty(Dirty::Paint | Dirty::Render);
    }
}

void NodeGeometryApi::set_filter_subtree(bool has_filter) {
    // Derived like `glass_subtree`: it can only change after a style change already marked a node.
    node().hints_.set_filter_subtree(has_filter);
}

void NodeGeometryApi::set_blend_mode(rendering::gpu::LayerBlendMode mode) {
    Node& self = node();
    if (self.write_slot<NodeDecor>([&](NodeDecor& decor) { return decor.set_blend_mode(mode); })) {
        // Paint-visible: the composite changes and damage must cover the dependency (the node's
        // own box, repainted whole when anything under it changes).
        self.mark_dirty(Dirty::Paint | Dirty::Render);
    }
}

void NodeGeometryApi::set_blend_subtree(bool has_blend) {
    // Derived like `glass_subtree`: it can only change after a style change already marked a node.
    // The flag lives on NodeDecor (see node_identity.hpp); a node without the slot reads false,
    // and storing it allocates the slot, which the write below does only on a change.
    Node& self = node();
    if (self.peek<NodeDecor>().blend_subtree != has_blend) {
        (void)self.write_slot<NodeDecor>([&](NodeDecor& decor) {
            const bool changed = decor.blend_subtree != has_blend;
            decor.set_blend_subtree_flag(has_blend);
            return changed;
        });
    }
}

void NodeGeometryApi::set_glass_subtree(bool has_glass) {
    // Derived state, not paint-visible on its own: it can only change when a style change already
    // marked the affected node, so it never raises damage by itself.
    node().hints_.set_glass_subtree(has_glass);
}

rhi::Mat3 NodeGeometryApi::world_transform() const {
    // Almost every node has no transform of its own, so the chain up to the nearest ancestor that
    // does (or the root) is a sum of offsets: the box origin and minus the parent's scroll. Summing
    // them replaces a 3x3 product per level, which damage and snapshot passes paid for every node
    // of a deep tree.
    float dx = 0.0f;
    float dy = 0.0f;
    const Node* at = &node();
    while (!at->hints_.has_transform()) {
        dx += at->bounds_.x;
        dy += at->bounds_.y;
        const Node* parent = at->parent_;
        if (parent == nullptr) {
            return rhi::Mat3::translation(dx, dy);
        }
        const float parent_zoom = parent->scroll_zoom_factor();
        if (parent_zoom != 1.0f) {
            // A scaled content space is not a pure translation: compose the rest as matrices
            // (content point p paints at p * zoom - scroll).
            return parent->world_transform() *
                   rhi::Mat3::translation(-parent->scroll_x_offset(), -parent->scroll_y_offset()) *
                   rhi::Mat3::scale(parent_zoom, parent_zoom) * rhi::Mat3::translation(dx, dy);
        }
        dx -= parent->scroll_x_offset();
        dy -= parent->scroll_y_offset();
        at = parent;
    }
    const rhi::Mat3 base = at->world_transform_composed();
    if (at == &node()) {
        return base;
    }
    return base * rhi::Mat3::translation(dx, dy);
}

rhi::Mat3 NodeGeometryApi::world_transform_composed() const {
    const Node& self = node();
    // bounds are parent-relative (layout writes them that way), so the box origin is part of the
    // local-to-parent transform; the placement's transform then acts around that box origin
    // (animation/rotation).
    const rhi::Mat3 local = rhi::Mat3::translation(self.bounds_.x, self.bounds_.y) *
                            self.peek<NodePlacement>().transform();
    if (self.parent_ != nullptr) {
        // Children of a scroll container live in content space: the parent's scroll shifts them
        // by -scroll without changing this node's own bounds or transform, and built-in pinch zoom
        // scales the content about its origin before that shift.
        const float zoom = self.parent_->scroll_zoom_factor();
        const rhi::Mat3 offset = rhi::Mat3::translation(-self.parent_->scroll_x_offset(),
                                                        -self.parent_->scroll_y_offset());
        const rhi::Mat3 content = zoom == 1.0f ? offset : offset * rhi::Mat3::scale(zoom, zoom);
        return self.parent_->world_transform() * content * local;
    }
    return local;
}

rhi::Rect NodeGeometryApi::world_bounds() const {
    const Node& self = node();
    const rhi::Mat3 world = world_transform();
    // The transform already carries the box origin, so the local rect starts at (0, 0).
    const float xs[4] = {0.0f, self.bounds_.width, self.bounds_.width, 0.0f};
    const float ys[4] = {0.0f, 0.0f, self.bounds_.height, self.bounds_.height};

    float min_x = std::numeric_limits<float>::max();
    float min_y = std::numeric_limits<float>::max();
    float max_x = std::numeric_limits<float>::lowest();
    float max_y = std::numeric_limits<float>::lowest();

    for (int i = 0; i < 4; ++i) {
        float x = 0;
        float y = 0;
        world.transform_point(xs[i], ys[i], x, y);
        min_x = std::min(min_x, x);
        min_y = std::min(min_y, y);
        max_x = std::max(max_x, x);
        max_y = std::max(max_y, y);
    }

    return rhi::Rect{min_x, min_y, max_x - min_x, max_y - min_y};
}

bool Node::hit_test(float x, float y) const {
    if (!rendered() || presence_exiting()) {
        return false;
    }

    rhi::Mat3 inverse;
    if (!world_transform().try_inverse(inverse)) {
        return false;
    }

    float local_x = 0;
    float local_y = 0;
    inverse.transform_point(x, y, local_x, local_y);
    // Box-local space starts at the origin; bounds_.x/.y only position the box in its parent.
    if (!rhi::Rect{0.0f, 0.0f, bounds_.width, bounds_.height}.contains(local_x, local_y)) {
        return false;
    }
    // `clip-path` (issue #615): a point painted outside the shape cannot be hit either.
    if (has_clip_shape()) {
        return clip_shape().contains(local_x, local_y);
    }
    return true;
}

namespace {

// Slack on the subtree-box prune, in box-local px. The box is already a superset of every
// descendant's hit area (each node adds a pixel of reach and children are mapped by their AABB), so
// this only absorbs the float difference between inverting a chain and inverting it one level at a
// time. It can only keep a subtree that could have been skipped, never skip one that could be hit.
constexpr float kPruneSlack = 0.5f;

} // namespace

Node* Node::hit_test_deep(float x, float y) {
    if (!rendered() || presence_exiting()) {
        return nullptr;
    }
    // The one full inversion of the call: the entry node may sit anywhere in the tree, so its point
    // is mapped through the whole parent chain. Everything below it maps one level at a time. A
    // node whose world transform is singular has no hit area and neither do its descendants.
    rhi::Mat3 inverse;
    if (!world_transform().try_inverse(inverse)) {
        return nullptr;
    }
    float local_x = 0;
    float local_y = 0;
    inverse.transform_point(x, y, local_x, local_y);
    return hit_test_local(local_x, local_y);
}

// A wide parent (a table body with thousands of rows) keeps the vertical extent of every child's
// painted box (wide_children.hpp), the box the prune above tests against. Only the children whose
// extent holds the point's y, and the ones that could not be bounded, can be hit, so the search
// binary-searches that window instead of asking every row from the last one up (two hit tests run
// per pointer move). Answers false, having done nothing, when the index does not apply; true with
// the topmost hit (or none) in `hit` otherwise, which is what the full scan would have found.
bool Node::hit_test_indexed(float x, float y, Node*& hit) {
    if (live_children().size() < kWideChildren) {
        return false;
    }
    (void)subtree_paint_bounds(); // fills the vertical index when it is stale
    WideChildren wide;
    const auto& children = live_children();
    if (!wide_children(wide) || !wide.has_y_index() || wide.y_min.size() != children.size() ||
        !std::isfinite(y)) {
        return false;
    }
    constexpr float kSlack = 1.0f; // the prune's slack, doubled for the one-level float difference
    const std::size_t first = static_cast<std::size_t>(
        std::upper_bound(wide.y_max.begin(), wide.y_max.end(), y - kSlack) - wide.y_max.begin());
    std::size_t last = static_cast<std::size_t>(
        std::lower_bound(wide.y_min.begin(), wide.y_min.end(), y + kSlack) - wide.y_min.begin());
    last = std::max(last, first);
    // Topmost first: later siblings over earlier ones, merging the window and the pinned list
    // from the high end.
    std::size_t window = last;
    std::size_t pinned = wide.pinned.size();
    while (window > first || pinned > 0) {
        const std::size_t from_window = window > first ? window - 1 : 0;
        const std::size_t from_pinned = pinned > 0 ? wide.pinned[pinned - 1] : 0;
        std::size_t position = 0;
        if (window > first && (pinned == 0 || from_window >= from_pinned)) {
            position = from_window;
            if (pinned > 0 && from_pinned == position) {
                --pinned; // the same child twice: visit it once
            }
            --window;
        } else {
            position = from_pinned;
            --pinned;
        }
        if (position < children.size()) {
            hit = children[position]->hit_test_in_parent_space(x, y);
            if (hit != nullptr) {
                return true;
            }
        }
    }
    return true;
}

Node* Node::hit_test_local(float local_x, float local_y) {
    // An exiting presence node and its whole subtree are not hit-testable (element-transitions-v1
    // section 3.4): the early return also covers descendants reached through this node.
    if (presence_exiting()) {
        return nullptr;
    }
    // `clip-path` (issue #615) clips the whole subtree, like the paint pass clips the whole
    // rendering: a point outside the shape hits neither this node nor any descendant.
    if (has_clip_shape()) {
        const NodeClip& clip = clip_shape();
        const rhi::Rect box{0.0f, 0.0f, bounds_.width, bounds_.height};
        // Paint pushes no clip for an empty box, so neither does the hit walk.
        if (!clip.contains(local_x, local_y) ||
            (clip.clips_overflow && box.width > 0.0f && box.height > 0.0f &&
             !box.contains(local_x, local_y))) {
            return nullptr;
        }
    }

    // A scroll container clips its children to its scrollport (the border box inset by
    // scrollport_insets, so a caller that set them to the border widths gets the padding box):
    // points outside cannot hit anything in the subtree.
    if (scrollable_x() || scrollable_y()) {
        const NodeScroll& scroll = peek<NodeScroll>();
        const float min_x = std::min(scroll.scrollport_left(), bounds_.width);
        const float min_y = std::min(scroll.scrollport_top(), bounds_.height);
        const float max_x = std::max(min_x, bounds_.width - scroll.scrollport_right());
        const float max_y = std::max(min_y, bounds_.height - scroll.scrollport_bottom());
        if (local_x < min_x || local_y < min_y || local_x > max_x || local_y > max_y) {
            // Children are clipped at the scrollport, but the container itself is still hit within
            // its own box (its border/padding area paints there).
            return input_.pointer_events() &&
                           rhi::Rect{0.0f, 0.0f, bounds_.width, bounds_.height}.contains(local_x,
                                                                                         local_y)
                       ? this
                       : nullptr;
        }
    }

    // Children live in content space: the parent's scroll shifts them by -scroll, and built-in
    // pinch zoom scales the content about its origin, so a point in this node's box space maps to
    // content `(local + scroll) / zoom`.
    const float zoom = scroll_zoom_factor();
    const float content_x =
        zoom == 1.0f ? local_x + scroll_x_offset() : (local_x + scroll_x_offset()) / zoom;
    const float content_y =
        zoom == 1.0f ? local_y + scroll_y_offset() : (local_y + scroll_y_offset()) / zoom;

    // Topmost first: highest z-index, and later siblings over earlier ones at equal z-index.
    Node* hit = nullptr;
    if (!hit_test_indexed(content_x, content_y, hit)) {
        for_each_by_z(live_children(), true, [&](Node& child) {
            hit = child.hit_test_in_parent_space(content_x, content_y);
            return hit != nullptr;
        });
    }
    if (hit != nullptr) {
        return hit;
    }

    // `pointer-events: none` skips only this node as a target; the child search above already ran,
    // so a descendant with `auto` is hit normally.
    return input_.pointer_events() &&
                   rhi::Rect{0.0f, 0.0f, bounds_.width, bounds_.height}.contains(local_x, local_y)
               ? this
               : nullptr;
}

Node* Node::hit_test_in_parent_space(float parent_x, float parent_y) {
    if (!rendered()) {
        return nullptr;
    }

    // Parent content space -> this node's box space: undo the box origin, then the transform that
    // acts around it (the same composition world_transform() builds).
    float local_x = 0;
    float local_y = 0;
    if (!hints_.has_transform()) {
        // The common case, decided from the first line alone: no matrix is read.
        local_x = parent_x - bounds_.x;
        local_y = parent_y - bounds_.y;
    } else if (peek<NodePlacement>().is_translation_only()) {
        const rhi::Mat3& placed = peek<NodePlacement>().transform();
        local_x = parent_x - bounds_.x - placed.m[2];
        local_y = parent_y - bounds_.y - placed.m[5];
    } else {
        rhi::Mat3 inverse;
        if (!(rhi::Mat3::translation(bounds_.x, bounds_.y) * peek<NodePlacement>().transform())
                 .try_inverse(inverse)) {
            return nullptr; // singular: no area here, and none below
        }
        inverse.transform_point(parent_x, parent_y, local_x, local_y);
    }

    // Prune by the cached subtree paint box. It covers every descendant's hit area and the whole
    // subtree when it cannot prove a bound (an infinite box), so a miss here cannot hide a hit.
    const rhi::Rect box = subtree_paint_bounds();
    if (std::isfinite(box.width) &&
        (local_x < box.x - kPruneSlack || local_y < box.y - kPruneSlack ||
         local_x > box.right() + kPruneSlack || local_y > box.bottom() + kPruneSlack)) {
        return nullptr;
    }
    return hit_test_local(local_x, local_y);
}

} // namespace tessera::ui
