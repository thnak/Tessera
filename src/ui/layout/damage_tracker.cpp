// SPDX-License-Identifier: MIT

#include "tessera/ui/layout/damage_pass.hpp"
#include "tessera/ui/layout/pixel_snap.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"

#include <iterator>
#include <stdexcept>
#include <utility>

namespace tessera::ui::layout {
namespace {

constexpr Dirty kDamageDomain = Dirty::Paint | Dirty::Render;

bool has_area(const rendering::rhi::Rect& bounds) {
    return bounds.width > 0.0f && bounds.height > 0.0f;
}

bool intersects(const rendering::rhi::Rect& lhs, const rendering::rhi::Rect& rhs) {
    return lhs.x < rhs.right() && rhs.x < lhs.right() && lhs.y < rhs.bottom() &&
           rhs.y < lhs.bottom();
}

// Appends the full box of every glass node whose 3 sigma dependency region intersects damage.
// The subtree flag prunes whole branches, so a non-glass tree costs one boolean per root.
// `visits` counts the nodes actually walked (Phase 1 counters): a pruned root counts nothing,
// which is what makes the walk's cost claim checkable instead of inferred (audit section 2 R3).
void collect_glass_boxes(const Node& node, const std::vector<rendering::rhi::Rect>& damage_rects,
                         float dpi_scale, std::vector<rendering::rhi::Rect>& out,
                         std::size_t& visits) {
    if (!node.rendered() || !node.glass_subtree()) {
        return;
    }
    ++visits;
    if (node.glass_blur_sigma() > 0.0f) {
        const rendering::rhi::Rect dependency = node_glass_dependency_rect(node, dpi_scale);
        for (const rendering::rhi::Rect& rect : damage_rects) {
            if (intersects(dependency, rect)) {
                const rendering::rhi::Rect box = snap_rect(node_damage_rect(node), dpi_scale);
                if (has_area(box)) {
                    out.push_back(box);
                }
                break;
            }
        }
    }
    for (const auto& child : node.live_children()) {
        collect_glass_boxes(*child, damage_rects, dpi_scale, out, visits);
    }
}

// Appends the whole region of every filtered node whose region intersects damage.
void collect_filter_boxes(const Node& node, const std::vector<rendering::rhi::Rect>& damage_rects,
                          float dpi_scale, std::vector<rendering::rhi::Rect>& out,
                          std::size_t& visits) {
    if (!node.rendered() || !node.filter_subtree()) {
        return;
    }
    ++visits;
    if (node.filter_reach() > 0.0f) {
        const rendering::rhi::Rect region = node_filter_region(node, dpi_scale);
        if (has_area(region)) {
            for (const rendering::rhi::Rect& rect : damage_rects) {
                if (intersects(region, rect)) {
                    out.push_back(region);
                    break;
                }
            }
        }
    }
    for (const auto& child : node.live_children()) {
        collect_filter_boxes(*child, damage_rects, dpi_scale, out, visits);
    }
}

// Appends the whole region of every blended node whose region intersects damage.
void collect_blend_boxes(const Node& node, const std::vector<rendering::rhi::Rect>& damage_rects,
                         float dpi_scale, std::vector<rendering::rhi::Rect>& out,
                         std::size_t& visits) {
    if (!node.rendered() || !node.blend_subtree()) {
        return;
    }
    ++visits;
    if (node.blend_mode() != rendering::gpu::LayerBlendMode::Normal) {
        const rendering::rhi::Rect region = node_blend_region(node, dpi_scale);
        if (has_area(region)) {
            for (const rendering::rhi::Rect& rect : damage_rects) {
                if (intersects(region, rect)) {
                    out.push_back(region);
                    break;
                }
            }
        }
    }
    for (const auto& child : node.live_children()) {
        collect_blend_boxes(*child, damage_rects, dpi_scale, out, visits);
    }
}

// The fused dependency walk (audit R3): a single pre-order traversal that collects every filter,
// blend and glass contribution in one pass. Pruning uses the UNION of the three subtree flags —
// a branch with none of the effects is skipped, and a rendered check stays per node, exactly as
// the per-kind walks pruned. A node may contribute to several kinds at once. Collection only
// records (dependency, box) pairs; the intersection tests and adds happen in the caller, kind by
// kind, against the live accumulator (DamageTracker::add_all_dependencies). `visits` counts the
// nodes actually walked: a pruned root counts nothing.
} // namespace

DamageTracker::DamageTracker(std::size_t max_entries)
    : capacity_(max_entries) {
    if (capacity_ == 0) {
        throw std::invalid_argument("damage tracker capacity must be greater than zero");
    }
}

void DamageTracker::remember(NodeId id, const rendering::rhi::Rect& bounds) {
    if (entries_.size() < capacity_) {
        entries_.push_back(Entry{id, bounds});
        index_.emplace(id, std::prev(entries_.end()));
        return;
    }
    // Full: the oldest entry and its index slot become the new ones, so a list that keeps making
    // rows allocates nothing here.
    const auto oldest = entries_.begin();
    auto slot = index_.extract(oldest->id);
    *oldest = Entry{id, bounds};
    entries_.splice(entries_.end(), entries_, oldest);
    slot.key() = id;
    slot.mapped() = oldest;
    index_.insert(std::move(slot));
}

DamagePassResult DamageTracker::add_scene_damage(const DirtyPass& dirty,
                                                 rendering::DamageAccumulator& damage,
                                                 float dpi_scale, float margin) {
    DamagePassResult result;
    result.overflowed = dirty.overflowed();

    for (const DirtyNode& entry : dirty.nodes()) {
        if (entry.node == nullptr || !has_any(entry.flags, kDamageDomain)) {
            continue;
        }

        const rendering::rhi::Rect current = node_damage_rect(*entry.node);
        const auto found = index_.find(entry.node->id());
        if (found != index_.end()) {
            const rendering::rhi::Rect previous = found->second->bounds;
            if (has_area(previous)) {
                damage.add(snap_rect(previous, dpi_scale), margin);
            }
        }

        if (has_area(current)) {
            damage.add(snap_rect(current, dpi_scale), margin);
        }
        ++result.nodes;

        if (found != index_.end()) {
            found->second->bounds = current;
            entries_.splice(entries_.end(), entries_, found->second);
        } else {
            remember(entry.node->id(), current);
        }
    }

    // A truncated dirty list cannot prove the damage is complete: the missing nodes may have
    // changed pixels anywhere in their (unknown) bounds. Over-damage is cheap and safe;
    // under-damage leaves stale pixels, so an overflow forces a full-target redraw.
    if (dirty.overflowed()) {
        damage.force_full_redraw();
    }
    result.rects = damage.rects().size();
    result.full_redraw = damage.full_redraw();
    return result;
}

std::size_t DamageTracker::add_glass_dependencies(const Node& root,
                                                  rendering::DamageAccumulator& damage,
                                                  float dpi_scale, float margin) {
    if (!root.rendered() || !root.glass_subtree() || damage.rects().empty()) {
        return 0;
    }
    // Adding to the accumulator invalidates its rect list, so the frame's damage is snapshotted
    // into reused scratch before the walk. Capacity persists across frames: a steady glass screen
    // does not allocate here.
    damage_scratch_.assign(damage.rects().begin(), damage.rects().end());
    glass_scratch_.clear();
    std::size_t visits = 0;
    collect_glass_boxes(root, damage_scratch_, dpi_scale, glass_scratch_, visits);
    // Published once per walk: the counter is a whole-walk count, so this is one relaxed add
    // per presented frame and never a per-node atomic (the perf-registry rule).
    perf::bump(perf::Counter::DependencyWalkVisits, visits);
    for (const rendering::rhi::Rect& box : glass_scratch_) {
        damage.add(box, margin);
    }
    return glass_scratch_.size();
}

std::size_t DamageTracker::add_blend_dependencies(const Node& root,
                                                  rendering::DamageAccumulator& damage,
                                                  float dpi_scale, float margin) {
    if (!root.rendered() || !root.blend_subtree() || damage.rects().empty()) {
        return 0;
    }
    damage_scratch_.assign(damage.rects().begin(), damage.rects().end());
    glass_scratch_.clear();
    std::size_t visits = 0;
    collect_blend_boxes(root, damage_scratch_, dpi_scale, glass_scratch_, visits);
    perf::bump(perf::Counter::DependencyWalkVisits, visits);
    for (const rendering::rhi::Rect& box : glass_scratch_) {
        damage.add(box, margin);
    }
    return glass_scratch_.size();
}

std::size_t DamageTracker::add_filter_dependencies(const Node& root,
                                                   rendering::DamageAccumulator& damage,
                                                   float dpi_scale, float margin) {
    if (!root.rendered() || !root.filter_subtree() || damage.rects().empty()) {
        return 0;
    }
    damage_scratch_.assign(damage.rects().begin(), damage.rects().end());
    glass_scratch_.clear();
    std::size_t visits = 0;
    collect_filter_boxes(root, damage_scratch_, dpi_scale, glass_scratch_, visits);
    perf::bump(perf::Counter::DependencyWalkVisits, visits);
    for (const rendering::rhi::Rect& box : glass_scratch_) {
        damage.add(box, margin);
    }
    return glass_scratch_.size();
}

void DamageTracker::collect_all_dependencies(const Node& node, float dpi_scale,
                                             std::vector<PendingDependency>& filter,
                                             std::vector<PendingDependency>& blend,
                                             std::vector<PendingDependency>& glass,
                                             std::size_t& visits) {
    if (!node.rendered() ||
        !(node.filter_subtree() || node.blend_subtree() || node.glass_subtree())) {
        return;
    }
    ++visits;
    if (node.filter_subtree() && node.filter_reach() > 0.0f) {
        const rendering::rhi::Rect region = node_filter_region(node, dpi_scale);
        if (has_area(region)) {
            filter.push_back({region, region});
        }
    }
    if (node.blend_subtree() && node.blend_mode() != rendering::gpu::LayerBlendMode::Normal) {
        const rendering::rhi::Rect region = node_blend_region(node, dpi_scale);
        if (has_area(region)) {
            blend.push_back({region, region});
        }
    }
    if (node.glass_subtree() && node.glass_blur_sigma() > 0.0f) {
        const rendering::rhi::Rect dependency = node_glass_dependency_rect(node, dpi_scale);
        const rendering::rhi::Rect box = snap_rect(node_damage_rect(node), dpi_scale);
        if (has_area(box)) {
            glass.push_back({dependency, box});
        }
    }
    for (const auto& child : node.live_children()) {
        collect_all_dependencies(*child, dpi_scale, filter, blend, glass, visits);
    }
}

void DamageTracker::add_all_dependencies(const Node& root, rendering::DamageAccumulator& damage,
                                         DependencyCounts& out, float dpi_scale, float margin) {
    out = {};
    // O(1) when the tree carries none of the three effects, or there is no damage to depend on:
    // same gating as the three separate walks (root flag + empty rect list).
    if (!root.rendered() ||
        !(root.filter_subtree() || root.blend_subtree() || root.glass_subtree()) ||
        damage.rects().empty()) {
        return;
    }
    // One fused walk collects every kind's candidates. No accumulator snapshot is taken: each
    // kind's intersection tests run against the live rect list and that kind's adds are deferred
    // until its tests finish, so `damage.add` (which can merge rects or latch a full redraw and
    // clear the list) cannot perturb a test in flight — and the next kind still sees this kind's
    // added rects, exactly as the separate walks did (filter before blend before glass).
    filter_scratch_.clear();
    blend_scratch_.clear();
    glass_pending_scratch_.clear();
    std::size_t visits = 0;
    collect_all_dependencies(root, dpi_scale, filter_scratch_, blend_scratch_,
                             glass_pending_scratch_, visits);
    // Published once per presented frame: the fusion changed the unit from per-kind to per-frame,
    // so the counter now reads one walk's visits instead of three (audit R3 evidence).
    perf::bump(perf::Counter::DependencyWalkVisits, visits);

    const auto apply = [this, &damage, margin](const std::vector<PendingDependency>& pending,
                                               std::size_t& count) {
        glass_scratch_.clear();
        for (const PendingDependency& entry : pending) {
            for (const rendering::rhi::Rect& rect : damage.rects()) {
                if (intersects(entry.dependency, rect)) {
                    glass_scratch_.push_back(entry.box);
                    break;
                }
            }
        }
        for (const rendering::rhi::Rect& box : glass_scratch_) {
            damage.add(box, margin);
        }
        count = glass_scratch_.size();
    };
    apply(filter_scratch_, out.filter);
    apply(blend_scratch_, out.blend);
    apply(glass_pending_scratch_, out.glass);
}

void DamageTracker::clear() {
    entries_.clear();
    index_.clear();
}

std::size_t DamageTracker::entries() const {
    return entries_.size();
}

std::optional<rendering::rhi::Rect> DamageTracker::previous_bounds(NodeId id) const {
    const auto found = index_.find(id);
    if (found == index_.end()) {
        return std::nullopt;
    }
    return found->second->bounds;
}

} // namespace tessera::ui::layout
