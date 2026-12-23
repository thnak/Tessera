// SPDX-License-Identifier: MIT
//
// The frame pipeline's view-timeline producer (issue #1721 slice 3); see the header for the
// ownership rule. Implementation notes:
//
// * Stability: each pair is ONE heap allocation (`ViewTimelinePairStorage` owns both axes'
//   `ViewTimeline`s). The pointers an animation entry borrows name the `ScrollTimeline` INSIDE
//   a pair, so a pair must never move while its entries live. The store holds `unique_ptr`s, so
//   vector growth moves only the pointers, never the pairs — the borrowed pointers stay valid
//   until `prune_absent` drops the pair, and pruning happens only after the caller stopped the
//   node's entries (same discipline as the root pair: pipeline-owned, borrowed for the frame).
// * Geometry, all in CONTENT coordinates of the nearest scrollable ancestor (the CSS rule):
//   subject start = the node's layout position inside that ancestor's content (its `bounds()`
//   origin accumulated up the ancestor chain, minus each intermediate scroller's offset, plus
//   the target scroller's offset); scrollport start = the scroller's offset; extents from
//   `bounds()` and the inset scrollport. With no scrollable ancestor the scrollport is the
//   scene root's box and coordinates are world coordinates via `world_bounds()` — the same two
//   numbers the algebra consumes (`subject_start`, `subject_extent`, `scrollport_start`,
//   `scrollport_extent`), so both cases share `set_cover`.
// * Cost: one id resolution per pair (the pipeline's retained lookup buffer over the tree —
//   O(tree log pairs) worst case, indexed steady-state), then an O(depth) ancestor walk per
//   live pair. Nothing else is walked per frame: no registry scan, no subtree walk.
// * Parked nodes (`!rendered()`: hidden or outside the rendered tree) freeze: their pair keeps
//   its last progress and epoch, so a parked scrub entry is `held` and never wakes the loop.

#include "node_lookup.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/frame/frame_view_timeline.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <algorithm>

namespace tessera::ui::frame {
namespace {

using tessera::ui::animation::ScrollAxis;

struct AxisSpan {
    float start = 0.0F;
    float extent = 0.0F;
};

// The subject's first painted position in an ancestor's content space: accumulate `bounds()`
// origins from `subject` up to (not including) `stop`, subtracting each intermediate node's
// scroll offset (children of a scroller live in its content space, shifted by -scroll).
AxisSpan subject_in_ancestor_content(const Node& subject, const Node* stop,
                                     ScrollAxis axis) noexcept {
    float start = 0.0F;
    float extent = 0.0F;
    for (const Node* current = &subject; current != nullptr && current != stop;
         current = current->parent()) {
        const tessera::rendering::rhi::Rect& box = current->bounds();
        if (axis == ScrollAxis::X) {
            start += box.x;
            extent = box.width;
        } else {
            start += box.y;
            extent = box.height;
        }
        const Node* parent = current->parent();
        if (parent == nullptr || parent == stop) {
            break;
        }
        start -= axis == ScrollAxis::X ? parent->scroll_x() : parent->scroll_y();
    }
    return AxisSpan{start, extent};
}

// The scrollport span of `ancestor` on one axis in its own content coordinates: start is the
// current offset plus the leading inset, extent is the inset viewport (`scrollport_width` /
// `scrollport_height` already subtract both insets).
AxisSpan scrollport_span(const Node& ancestor, ScrollAxis axis) noexcept {
    if (axis == ScrollAxis::X) {
        return AxisSpan{ancestor.scroll_x() + ancestor.scrollport_left(),
                        scrollport_width(ancestor)};
    }
    return AxisSpan{ancestor.scroll_y() + ancestor.scrollport_top(), scrollport_height(ancestor)};
}

// The viewport span when there is no scrollable ancestor: the scene root's box (the initial
// containing block) in world coordinates, read through the same span shape.
AxisSpan root_viewport_span(const Node& root, ScrollAxis axis) noexcept {
    const tessera::rendering::rhi::Rect& box = root.bounds();
    return AxisSpan{axis == ScrollAxis::X ? box.x : box.y,
                    axis == ScrollAxis::X ? box.width : box.height};
}

void sync_axis(animation::ViewTimeline& timeline, const Node& subject, const Node* scroller,
               const Node& root, ScrollAxis axis) noexcept {
    timeline.set_axis(axis);
    if (scroller != nullptr) {
        const AxisSpan subject_span = subject_in_ancestor_content(subject, scroller, axis);
        const AxisSpan port = scrollport_span(*scroller, axis);
        timeline.set_cover(subject_span.start, subject_span.extent, port.start, port.extent);
        return;
    }
    // No scrollable ancestor: viewport-relative (world coordinates). The subject's world start
    // comes from `world_bounds()` (transforms and every scroller offset already applied); the
    // "scrollport" is the root box itself. A subject outside the root box reads progress 0 or 1
    // by the same clamp — there is no scroll to scrub it back.
    const tessera::rendering::rhi::Rect world = subject.world_bounds();
    const AxisSpan port = root_viewport_span(root, axis);
    timeline.set_cover(axis == ScrollAxis::X ? world.x : world.y,
                       axis == ScrollAxis::X ? world.width : world.height, port.start, port.extent);
}

} // namespace

ViewTimelinePairStorage::ViewTimelinePairStorage() {
    x.set_axis(animation::ScrollAxis::X);
    y.set_axis(animation::ScrollAxis::Y);
}

std::size_t ViewTimelineStore::lower_index(std::uint64_t node_id) const noexcept {
    const auto found =
        std::lower_bound(entries_.begin(), entries_.end(), node_id,
                         [](const Entry& entry, std::uint64_t id) { return entry.id < id; });
    return static_cast<std::size_t>(found - entries_.begin());
}

ViewTimelinePairStorage* ViewTimelineStore::resolve(std::uint64_t node_id) {
    const std::size_t at = lower_index(node_id);
    if (at < entries_.size() && entries_[at].id == node_id) {
        return entries_[at].pair.get();
    }
    auto pair = std::make_unique<ViewTimelinePairStorage>();
    ViewTimelinePairStorage* raw = pair.get();
    entries_.insert(entries_.begin() + static_cast<std::ptrdiff_t>(at),
                    Entry{node_id, std::move(pair)});
    return raw;
}

const ViewTimelinePairStorage* ViewTimelineStore::find(std::uint64_t node_id) const noexcept {
    const std::size_t at = lower_index(node_id);
    return at < entries_.size() && entries_[at].id == node_id ? entries_[at].pair.get() : nullptr;
}

std::size_t ViewTimelineStore::prune_absent(const std::vector<std::uint64_t>& live_ids) {
    return std::erase_if(entries_, [&](const Entry& entry) {
        return !std::binary_search(live_ids.begin(), live_ids.end(), entry.id);
    });
}

std::vector<std::uint64_t> view_store_ids(const ViewTimelineStore& store) {
    std::vector<std::uint64_t> ids;
    ids.reserve(store.size());
    for (std::size_t index = 0; index < store.size(); ++index) {
        ids.push_back(store.id_at(index));
    }
    return ids;
}

bool sync_view_pair(Node& root, Node& subject, ViewTimelinePairStorage& pair) noexcept {
    if (!subject.rendered()) {
        return false; // parked: progress frozen, epoch untouched (the held-settle discipline)
    }
    // Nearest scrollable ancestor, this axis's own scroller included on the parent chain:
    // CSS walks ancestors only (the subject itself is never its own scrollport for view()).
    const Node* scroller = nullptr;
    for (const Node* current = subject.parent(); current != nullptr; current = current->parent()) {
        if ((current->scrollable_x() || current->scrollable_y())) {
            scroller = current;
            break;
        }
    }
    // Both axes sync against the SAME ancestor (the CSS nearest scroll container); an axis the
    // container cannot scroll still reads cover progress against its static scrollport, which
    // is the spec's behavior for a one-axis scroller.
    sync_axis(pair.x, subject, scroller, root, ScrollAxis::X);
    sync_axis(pair.y, subject, scroller, root, ScrollAxis::Y);
    return true;
}

animation::ViewTimelinePair FramePipeline::view_pair_for(std::uint64_t node_id) {
    ViewTimelinePairStorage* pair = view_timelines_.resolve(node_id);
    return {&pair->x, &pair->y};
}

const animation::ViewTimeline* FramePipeline::view_timeline_for(std::uint64_t node_id,
                                                                animation::ScrollAxis axis) const {
    const ViewTimelinePairStorage* pair = view_timelines_.find(node_id);
    if (pair == nullptr) {
        return nullptr;
    }
    return axis == animation::ScrollAxis::X ? &pair->x : &pair->y;
}

void FramePipeline::sync_view_timelines(Node& root) {
    if (view_timelines_.size() == 0) {
        return; // no view-bound node was ever started: a steady frame pays nothing
    }
    std::vector<std::uint64_t>& live = view_live_ids_scratch_;
    live.clear();
    live.reserve(view_timelines_.size());
    for (std::size_t index = 0; index < view_timelines_.size(); ++index) {
        live.push_back(view_timelines_.id_at(index));
    }
    detail::NodeLookup lookup(node_lookup_buffer_);
    detail::resolve_ids(root, lookup, live, [](std::uint64_t id) { return id; });
    std::vector<std::uint64_t>& kept = view_live_ids_scratch_;
    kept.clear();
    for (std::size_t index = 0; index < view_timelines_.size(); ++index) {
        const std::uint64_t id = view_timelines_.id_at(index);
        Node* subject = lookup.find(id);
        if (subject == nullptr) {
            // Node removed (or the tree swapped): stop its entries FIRST (the borrowed
            // `ScrollTimeline*` must not outlive the pair), then prune below. `stop_target`
            // on an id with no entries is a no-op, so this stays cheap for parked-only pairs.
            if (animations_ != nullptr) {
                (void)animations_->stop_target(id);
            }
            continue;
        }
        kept.push_back(id);
        // Parked (`!rendered()`) returns false inside and freezes progress; a live subject
        // re-derives from current geometry every frame, so reparenting (a new nearest
        // scroller) is picked up here with no restyle.
        (void)sync_view_pair(root, *subject, *view_timelines_.pair_at(index));
    }
    (void)view_timelines_.prune_absent(kept); // `kept` is in the store's id order
}

} // namespace tessera::ui::frame
