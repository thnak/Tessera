// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <thread>
#include <vector>

namespace tessera::ui::layout {

// A value snapshot of one node's committed layout, in logical pixels
// (docs/design/layout-observation.md section 5.9).
struct LayoutInfo {
    rhi::Rect border_box;    // root-relative, untransformed (from LayoutResult)
    rhi::Rect content_box;   // border box inset by padding and border
    rhi::Rect visual_bounds; // Node::world_bounds(): transform and scroll applied
    float dpi_scale = 1.0f;
    std::uint64_t generation = 0; // the publish that produced the snapshot
};

// The query side of layout: the host publishes each finished layout once, and anything can then
// read sizes without running or forcing layout (so reads never thrash). Reading and writing are
// separate on purpose: publishing is the only mutation, and it happens at one defined point after
// `apply_layout`.
//
// Storage is the boxes in tree order plus an id index sorted by id; both keep their capacity
// between publishes, so a steady tree publishes without allocating. A publish whose tree differs
// from the previous one by one contiguous run of nodes (a few inserted or removed) patches the
// index in O(n) instead of sorting it again. UI thread only: `publish` and `find` assert the owner
// thread in debug builds, like `UpdateScheduler`.
class LayoutReadModel {
public:
    // Replaces the committed layout and bumps the generation. `dpi_scale` is the window's device
    // scale for this layout.
    void publish(const LayoutResult& result, float dpi_scale);

    // The committed layout of `node`, or nullopt when it was not part of the last published result
    // (not yet laid out, or added since). `visual_bounds` is read from the node at call time, so it
    // reflects the current transform and scroll offset.
    [[nodiscard]] std::optional<LayoutInfo> find(const Node& node) const;

    // Number of publishes so far; 0 before the first. Equal generations mean equal layout.
    [[nodiscard]] std::uint64_t generation() const {
        return generation_;
    }
    [[nodiscard]] std::size_t size() const {
        return entries_.size();
    }

private:
    struct Entry {
        std::uint64_t id = 0;
        rhi::Rect border_box;
        LayoutInsets insets; // the content box is the border box inset by these
    };
    // One id and where its entry sits in `entries_`.
    struct IndexItem {
        std::uint64_t id = 0;
        std::uint32_t position = 0;
    };

    void rebuild_index();
    // Brings `index_` up to date when `entries_` (already replaced) differs from the previous
    // tree order only inside one run: `prefix` leading and the trailing positions are the same ids,
    // `old_run` ids left the middle and `new_run` entered it, out of `old_count` before. Returns
    // false when the run is too large to patch, and the caller rebuilds.
    bool patch_index(std::size_t prefix, std::size_t old_run, std::size_t new_run,
                     std::size_t old_count);

    std::vector<Entry> entries_;   // tree order, as published
    std::vector<Entry> next_;      // the entries being built; swapped with `entries_`
    std::vector<IndexItem> index_; // sorted by id
    std::vector<IndexItem> scratch_;
    float dpi_scale_ = 1.0f;
    std::uint64_t generation_ = 0;
    std::thread::id owner_ = std::this_thread::get_id();
};

} // namespace tessera::ui::layout
