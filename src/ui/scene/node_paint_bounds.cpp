// SPDX-License-Identifier: MIT

// The cached subtree paint box of `ui::Node` (issue #735, slice C) and the vertical index a wide
// parent keeps beside it (include/tessera/ui/scene/wide_children.hpp). Split out of
// node_geometry.cpp, which is at its size budget.

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "wide_table.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace tessera::ui {
namespace {

// The reach a node's own paint adds beyond its border box: the synced box-shadow outsets, three
// glass sigmas (the visible tail of the blur) and one pixel of antialiasing/pixel-snap slack. This
// mirrors paint::detail::reaches_cull exactly, so the cached subtree box is a superset of what the
// paint pass emits for the node.
float paint_reach(float outset, float sigma) {
    const float shadow = std::isfinite(outset) && outset > 0.0f ? outset : 0.0f;
    const float glass = 3.0f * (std::isfinite(sigma) && sigma > 0.0f ? sigma : 0.0f);
    return shadow + glass + 1.0f;
}

rhi::Rect unbounded_paint_box() {
    constexpr float kInf = std::numeric_limits<float>::infinity();
    return rhi::Rect{-kInf, -kInf, kInf, kInf};
}

rhi::Rect union_rect(const rhi::Rect& lhs, const rhi::Rect& rhs) {
    if (!std::isfinite(lhs.width) || !std::isfinite(rhs.width)) {
        return unbounded_paint_box();
    }
    const float min_x = std::min(lhs.x, rhs.x);
    const float min_y = std::min(lhs.y, rhs.y);
    const float max_x = std::max(lhs.right(), rhs.right());
    const float max_y = std::max(lhs.bottom(), rhs.bottom());
    return rhi::Rect{min_x, min_y, max_x - min_x, max_y - min_y};
}

// The AABB of `rect` under `matrix`. A local copy of paint::detail::transformed_aabb: this TU is
// the scene layer and must not include a paint header for it.
rhi::Rect mapped_aabb(const rhi::Mat3& matrix, const rhi::Rect& rect) {
    float xs[4];
    float ys[4];
    matrix.transform_point(rect.x, rect.y, xs[0], ys[0]);
    matrix.transform_point(rect.right(), rect.y, xs[1], ys[1]);
    matrix.transform_point(rect.right(), rect.bottom(), xs[2], ys[2]);
    matrix.transform_point(rect.x, rect.bottom(), xs[3], ys[3]);
    const auto [min_x, max_x] = std::minmax_element(xs, xs + 4);
    const auto [min_y, max_y] = std::minmax_element(ys, ys + 4);
    return rhi::Rect{*min_x, *min_y, *max_x - *min_x, *max_y - *min_y};
}

// True when the payload paint would emit for a text node is exactly the plain text run layout
// measured, so `text_fits_box` actually describes it. Mirrors paint::detail::text_payload_is_plain:
// the scene layer cannot include a paint header, and the two must agree or the cached box would
// claim a bound the paint pass does not honour. Spans paint one run per span with that span's own
// style, a decoration paints a caret past the measured line, `max_lines` truncation is measured
// with the full text, and a font override re-measures with metrics layout never saw.
bool text_payload_is_plain(const PaintData& data) {
    return data.spans().empty() && !data.decoration().has_value() && data.max_lines == 0 &&
           data.text_style().font_size <= 0.0f && data.text_style().font_weight <= 0 &&
           !data.text_style().baseline_offset.has_value();
}

// True when this node's own paint is bounded by its box. Text is the one payload that can leave it:
// wrapped lines advance past the content box and are not clipped, so only layout's fit fact on a
// plain payload proves containment.
bool own_paint_is_bounded(const Node& node) {
    const auto& data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Text) {
        return true;
    }
    const bool paints_content =
        !data->text.empty() || !data->spans().empty() ||
        (data->decoration().has_value() &&
         (data->decoration()->composition_active || !data->decoration()->placeholder.empty()));
    if (!paints_content) {
        return true;
    }
    return node.text_fits_box() && text_payload_is_plain(*data);
}

} // namespace

// Cached subtree paint box (issue #735, slice C).
//
// The box is the union, in this node's local space (origin at its own box origin, the space
// `transform_` acts in), of its own painted box and every descendant's, so the paint pass can
// reject a whole subtree with one test at its root instead of visiting every node in it.
//
// INVALIDATION. The cache is cleared by `mark_dirty(Dirty::Paint)` on the node and on every
// ancestor it already walks, and every mutation that can move a painted pixel marks Paint:
// `set_bounds`, `set_transform`, `set_paint_outsets`, `set_glass_blur_sigma`, `set_filter_reach`,
// `set_scroll_offset`, `set_scrollport_insets`, `set_scrollable_x/y`, `set_paint_data`,
// `set_visible`, `set_style_hidden`, `set_z_index`, and `add_child`/`insert_child`/`remove_child`.
// That is why the mandated points need no separate call: they all reach `mark_dirty`. The two
// mutations that deliberately mark no dirty domain are handled explicitly, because they still
// change the box: `set_span_bounds` (derived paint data, no independent size) and
// `set_text_fits_box` (a layout fact that decides whether a text payload is bounded). Nothing else
// can change a painted box without marking Paint, so no stale box survives a mutation.
//
// SOUNDNESS. A node whose own paint can leave its box - a text payload layout has not proved fits -
// makes the whole subtree unbounded, and an unbounded box is never culled. That is the same
// conservative rule paint::detail::own_emission_bounded applies per node, hoisted to the subtree so
// one unbounded descendant disables the skip for every ancestor. A scroll container's children are
// not clipped here (the clip is a style question this layer cannot answer), which only ever makes
// the box larger, never smaller.
void NodeGeometryApi::invalidate_subtree_paint_bounds() const {
    const Node& self = node();
    // The walk is const (issue #733 item 4): the cache slot is `mutable`, so a const node can clear
    // its own and every ancestor's cached box without casting the parent chain.
    for (const Node* cursor = &self; cursor != nullptr; cursor = cursor->parent_) {
        cursor->ident().box.invalidate_cache();
    }
}

rhi::Rect NodeGeometryApi::subtree_paint_bounds() const {
    const Node& self = node();
    const NodeSubtreeBox& cached = self.ident().box;
    if (cached.cache_valid()) {
        return cached.cached_box(); // cached, including the infinite "unbounded" answer
    }

    const NodePaintOutsets& paint = self.peek<NodeDecor>().paint;
    const PaintOutsets& outsets = paint.outsets();
    const float sigma = paint.glass_blur_sigma();
    const float left = paint_reach(outsets.left, sigma);
    const float top = paint_reach(outsets.top, sigma);
    const float right = paint_reach(outsets.right, sigma);
    const float bottom = paint_reach(outsets.bottom, sigma);
    rhi::Rect box{-left, -top, self.bounds_.width + left + right,
                  self.bounds_.height + top + bottom};

    // Text is the one payload that can paint outside its box (wrapped lines advance past the
    // content box and are not clipped). Layout's fit fact on a plain payload is the only proof it
    // stays inside; anything richer leaves the subtree unbounded.
    if (!own_paint_is_bounded(self)) {
        box = unbounded_paint_box();
    }

    // A filtered node's layer holds its whole subtree, so the filter's halo surrounds the union of
    // the children too (an overflowing child blurs just like the box does). The node's own box
    // already carries the halo through its outsets, so only the children's union grows here.
    const float halo = paint.filter_reach();
    // A zero-size node that paints nothing (a `display: contents` component host, the common case)
    // has no pixels of its own, so its box must not enter the union: it sits at its parent's
    // origin, and a row far down a scroll list would otherwise carry a box that stretches back to
    // the top of the list, inside the viewport, and the subtree could never be culled (3000 rows
    // painted one host each per frame).
    bool has_box = self.bounds_.width != 0.0f || self.bounds_.height != 0.0f ||
                   outsets.left > 0.0f || outsets.top > 0.0f || outsets.right > 0.0f ||
                   outsets.bottom > 0.0f || sigma > 0.0f || halo > 0.0f ||
                   self.paint_data().has_value() || !std::isfinite(box.width);
    // A wide parent records each child's vertical extent for the paint cull's binary search (see
    // wide_children.hpp). It is only valid for unrotated, unstacked, rendered children laid out in
    // ascending order, so the first child that breaks that drops the whole index. A child whose
    // subtree cannot be bounded (text layout has not proved fits) is not dropped from it: one such
    // row would otherwise stop the other 3,000 from being culled. It is pinned instead, so the
    // paint pass visits it on every frame as it always did.
    wide::WideEntry* wide = halo > 0.0f ? nullptr : self.wide_entry();
    if (wide != nullptr) {
        wide->clear_y();
        wide->y_min.reserve(self.children_.size());
        wide->y_max.reserve(self.children_.size());
    }
    const auto drop_index = [&self, &wide] {
        wide = nullptr; // the index is dropped, not partially kept
        if (wide::WideEntry* entry = self.wide_entry()) {
            entry->clear_y();
        }
    };
    std::size_t position = 0;
    for (const auto& child : self.live_children()) {
        const rhi::Rect child_box = child->subtree_paint_bounds();
        if (!std::isfinite(child_box.width)) {
            box = unbounded_paint_box();
            if (wide == nullptr) {
                break;
            }
            if (wide->pinned.size() >= wide::kMaxPinnedChildren) {
                drop_index();
                break;
            }
            wide->pinned.push_back(static_cast<std::uint32_t>(position++));
            // A placeholder that keeps both columns non-decreasing; the pinned list, not the
            // binary search, is what visits this child.
            constexpr float kLowest = std::numeric_limits<float>::lowest();
            wide->y_min.push_back(wide->y_min.empty() ? kLowest : wide->y_min.back());
            wide->y_max.push_back(wide->y_max.empty() ? kLowest : wide->y_max.back());
            continue;
        }
        ++position;
        // A child's local space is positioned at its box origin and then transformed around it; the
        // parent's scroll offset shifts the whole content and built-in pinch zoom scales it about
        // the content origin. This is the same composition world_transform() performs, one level
        // down.
        const float zoom = self.zoom();
        const rhi::Mat3 to_parent =
            zoom == 1.0f
                ? rhi::Mat3::translation(child->bounds().x - self.scroll_x_offset(),
                                         child->bounds().y - self.scroll_y_offset()) *
                      child->transform()
                : rhi::Mat3::translation(-self.scroll_x_offset(), -self.scroll_y_offset()) *
                      rhi::Mat3::scale(zoom, zoom) *
                      rhi::Mat3::translation(child->bounds().x, child->bounds().y) *
                      child->transform();
        rhi::Rect mapped = mapped_aabb(to_parent, child_box);
        if (halo > 0.0f) {
            mapped = rhi::Rect{mapped.x - halo, mapped.y - halo, mapped.width + 2.0f * halo,
                               mapped.height + 2.0f * halo};
        }
        box = has_box ? union_rect(box, mapped) : mapped;
        has_box = true;
        if (wide != nullptr) {
            const float low = mapped.y;
            const float high = mapped.y + mapped.height;
            const bool ordered =
                std::isfinite(low) && std::isfinite(high) &&
                (wide->y_min.empty() || (low >= wide->y_min.back() && high >= wide->y_max.back()));
            if (ordered && child->rendered() && !child->hints_.has_z_index() &&
                !child->hints_.has_transform()) {
                wide->y_min.push_back(low);
                wide->y_max.push_back(high);
            } else {
                drop_index();
            }
        }
    }

    self.ident().box.store_box(box);
    return box;
}

} // namespace tessera::ui
