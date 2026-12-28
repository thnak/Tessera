// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/damage.hpp"
#include "tessera/ui/scene/dirty_pass.hpp"

#include <cstddef>
#include <list>
#include <optional>
#include <unordered_map>
#include <vector>

namespace tessera::ui::layout {

struct DamagePassResult {
    std::size_t nodes = 0;
    std::size_t rects = 0;
    bool full_redraw = false;
    bool overflowed = false;
};

DamagePassResult add_scene_damage(const DirtyPass& dirty, rendering::DamageAccumulator& damage,
                                  float dpi_scale = 1.0f, float margin = 0.0f);

// Paint-side damage rect for a node: its world bounds (grown by Node::paint_outsets for shadows)
// for every kind. Text is deliberately not
// tightened (docs/design/dirty-rendering.md 8.2). Callers snap the rect themselves.
[[nodiscard]] rendering::rhi::Rect node_damage_rect(const Node& node);

// The paint dependency region of a glass node in device pixels: its box grown by 3 * sigma
// (docs/specs/glass-v1.md section 7). Damage that intersects this region must repaint the glass
// node; damage outside it cannot change a blurred pixel. Empty for a node with no backdrop-filter.
[[nodiscard]] rendering::rhi::Rect node_glass_dependency_rect(const Node& node,
                                                              float dpi_scale = 1.0f);

// The region a filtered node owns, in device pixels: its subtree paint box (the node, its children
// and the filter's halo around both) mapped to the world. It is both the node's dependency region
// and the box that must be repainted whole when damage touches it, because a filtered pixel
// anywhere in it may depend on the changed one. Empty for a node with no layer `filter`.
[[nodiscard]] rendering::rhi::Rect node_filter_region(const Node& node, float dpi_scale = 1.0f);

// The region a blended node's group owns, in device pixels: its subtree paint box (the node and
// its children, halo included) mapped to the world, the same region a filter owns. A blend reads
// the backdrop under every pixel of that box, so damage intersecting it must repaint the blended
// node whole, and the box is what is added. Empty for a node whose `mix-blend-mode` is `normal`.
[[nodiscard]] rendering::rhi::Rect node_blend_region(const Node& node, float dpi_scale = 1.0f);

class DamageTracker {
public:
    explicit DamageTracker(std::size_t max_entries = 4096);

    DamagePassResult add_scene_damage(const DirtyPass& dirty, rendering::DamageAccumulator& damage,
                                      float dpi_scale = 1.0f, float margin = 0.0f);

    // Grows accumulated damage so glass nodes stay correct (docs/specs/glass-v1.md section 7):
    // every glass node whose 3 sigma dependency region intersects the damage already accumulated
    // gets its full box added, because a blurred pixel anywhere in the box may have changed. A tree
    // with no glass node does nothing (the subtree flag prunes the walk), so non-glass scenes are
    // unchanged. Returns how many glass nodes were added. Call it after every damage source of the
    // frame has been accumulated and before the redraw plan is built.
    std::size_t add_glass_dependencies(const Node& root, rendering::DamageAccumulator& damage,
                                       float dpi_scale = 1.0f, float margin = 0.0f);

    // The same rule for layer filters (docs/design/gpu/offscreen-layers.md section 5d): a filtered
    // node whose region (`node_filter_region`) intersects the accumulated damage gets its whole
    // region added, because the filter reads pixels up to its reach away. Pruned by the node's
    // `filter_subtree` flag, independent of glass, and run before the glass walk so a backdrop
    // blur sees the filter's repaint. Returns how many filtered nodes were added.
    std::size_t add_filter_dependencies(const Node& root, rendering::DamageAccumulator& damage,
                                        float dpi_scale = 1.0f, float margin = 0.0f);

    // The same rule for `mix-blend-mode` (offscreen-layers.md section 5.2g): a blended node's
    // composite reads the backdrop under its whole box, so damage intersecting that box
    // (`node_blend_region`) adds the whole region, because a blended pixel anywhere in it may
    // have changed — the backdrop change repainted under the node is invisible until the node is
    // repainted over it. Pruned by the node's `blend_subtree` flag. Returns how many blended
    // nodes were added.
    std::size_t add_blend_dependencies(const Node& root, rendering::DamageAccumulator& damage,
                                       float dpi_scale = 1.0f, float margin = 0.0f);

    // Fused entry point: ONE union-pruned walk over the tree collects every filter, blend and
    // glass dependency (a node may contribute several kinds), then applies them in filter, blend,
    // glass order so a kind's added rect is a damage source for the kinds after it — the same
    // cross-kind chaining the three separate walks produced. Publishing `visits` needs no snapshot
    // of the accumulator: each kind's tests run against the live rect list and its own adds are
    // deferred until that kind's tests finish (the accumulator's add can merge or latch a full
    // redraw mid-phase). A tree with none of the three effects returns in O(1). Counts per kind go
    // into `out` (filter_dependencies / blend_dependencies / glass_dependencies); the counter is
    // published once per presented frame, not once per kind.
    struct DependencyCounts {
        std::size_t filter = 0;
        std::size_t blend = 0;
        std::size_t glass = 0;
    };
    void add_all_dependencies(const Node& root, rendering::DamageAccumulator& damage,
                              DependencyCounts& out, float dpi_scale = 1.0f, float margin = 0.0f);
    void clear();

    [[nodiscard]] std::size_t entries() const;
    [[nodiscard]] std::size_t capacity() const {
        return capacity_;
    }
    [[nodiscard]] std::optional<rendering::rhi::Rect> previous_bounds(NodeId id) const;

private:
    struct Entry {
        NodeId id = 0;
        rendering::rhi::Rect bounds;
    };

    // Tracks a node seen for the first time, forgetting the oldest one when full.
    void remember(NodeId id, const rendering::rhi::Rect& bounds);

    std::list<Entry> entries_;
    std::unordered_map<NodeId, std::list<Entry>::iterator> index_;
    std::size_t capacity_ = 0;
    // Reused scratch for the dependency walks, so a steady effect frame does not allocate.
    // `damage_scratch_` snapshots the accumulator for the per-kind walks; the fused walk needs no
    // snapshot (its per-kind adds are deferred until that kind's tests finish, so it tests the
    // live rect list). `glass_scratch_` is the per-kind box list the fused phases also reuse.
    std::vector<rendering::rhi::Rect> damage_scratch_;
    std::vector<rendering::rhi::Rect> glass_scratch_;
    struct PendingDependency {
        rendering::rhi::Rect dependency;
        rendering::rhi::Rect box;
    };
    static void collect_all_dependencies(const Node& node, float dpi_scale,
                                         std::vector<PendingDependency>& filter,
                                         std::vector<PendingDependency>& blend,
                                         std::vector<PendingDependency>& glass,
                                         std::size_t& visits);
    std::vector<PendingDependency> filter_scratch_;
    std::vector<PendingDependency> blend_scratch_;
    std::vector<PendingDependency> glass_pending_scratch_;
};

} // namespace tessera::ui::layout
