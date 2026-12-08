// SPDX-License-Identifier: MIT
//
// Treemap layout unit (docs/design/chart-matrix-types.md section 3). Pure geometry: a tree of named
// values in, one rectangle per node out, by the squarified algorithm (rectangles as close to
// squares as the data allows, every sibling area proportional to its value). A group's value is the
// sum of its children; a leaf's value is its own. Groups draw a header band for their name and lay
// their children in the body below it. No rendering, no text, no clock.
//
// Node ids are the pre-order index of the node in the full tree (the root is 0), stable while the
// tree keeps its shape, so a tween and the drill-down path can name a node. Drill-down is a model
// (TreemapDrill): the view root is any group of the tree, the breadcrumb is the path of ids to it,
// and layout_treemap lays out only that subtree over the whole area.

#pragma once

#include "tessera/ui/chart/chart_matrix_common.hpp"

#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::chart {

struct TreemapNode {
    std::string name;
    double value = 0.0; // a leaf's size; ignored when the node has children
    std::vector<TreemapNode> children;
    std::optional<rendering::path::Rgba8> color;
};

struct TreemapOptions {
    rendering::rhi::Rect area;
    float gap = 2.0f;      // between siblings
    float padding = 3.0f;  // inside a group, around its children
    float header = 16.0f;  // a group's name band; 0 draws none
    int max_depth = 6;     // levels shown below the view root; deeper groups draw as one tile
    float min_side = 2.0f; // a tile narrower or shorter than this is not laid out
    std::size_t focus = 0; // the view root (a node id)
    std::vector<rendering::path::Rgba8> palette; // top-level children take it in turn
};

struct TreemapTile {
    std::size_t id = 0;               // node id in the full tree
    std::size_t parent = kMatrixNone; // tile index of the parent tile, kMatrixNone at the top level
    int depth = 0;                    // 0 for the children of the view root
    std::string name;
    double value = 0.0;
    double share = 0.0; // value / the view root's value
    rendering::rhi::Rect rect;
    rendering::rhi::Rect body; // where the children go (rect for a leaf)
    bool group = false;        // has laid-out children
    bool collapsed = false;    // a group shown as one tile (depth limit or too small)
    rendering::path::Rgba8 color;
};

struct TreemapLayout {
    std::vector<TreemapTile> tiles; // pre-order: a parent before its children
    std::size_t focus = 0;
    std::vector<std::size_t> breadcrumb; // ids from the root to the view root, inclusive
    std::vector<std::string> breadcrumb_names;
    double total = 0.0; // the view root's value
    std::vector<MatrixDiagnostic> diagnostics;
};

inline constexpr std::size_t kMaxTreemapNodes = 100000;

// Squarified layout of `values` (any order; non-finite and non-positive values get an empty rect)
// into `area`. The rectangles tile the area exactly: their areas sum to the area, each in
// proportion to its value. The result is in input order.
[[nodiscard]] std::vector<rendering::rhi::Rect> squarify(const std::vector<double>& values,
                                                         const rendering::rhi::Rect& area);

[[nodiscard]] TreemapLayout layout_treemap(const TreemapNode& root, const TreemapOptions& options);

// The value of a node: its own for a leaf, the sum of valid children otherwise.
[[nodiscard]] double treemap_value(const TreemapNode& node) noexcept;
[[nodiscard]] std::size_t treemap_node_count(const TreemapNode& root) noexcept;
// The node with pre-order id `id`, or nullptr.
[[nodiscard]] const TreemapNode* treemap_find(const TreemapNode& root, std::size_t id) noexcept;

// The deepest tile under a point (layout pixels), or kMatrixNone.
[[nodiscard]] std::size_t treemap_tile_at(const TreemapLayout& layout,
                                          rendering::path::PointF point) noexcept;

// Drill-down state. `drill(root, id)` makes group `id` the view root when it is a descendant of the
// current view root; `up` goes one level back; both return false and change nothing otherwise.
class TreemapDrill {
public:
    [[nodiscard]] std::size_t focus() const noexcept {
        return path_.empty() ? 0 : path_.back();
    }
    [[nodiscard]] const std::vector<std::size_t>& path() const noexcept {
        return path_;
    }
    bool drill(const TreemapNode& root, std::size_t id);
    bool up();
    void reset() noexcept {
        path_.clear();
    }
    // Drops a path whose ids no longer name nested groups (the tree changed).
    void validate(const TreemapNode& root);

private:
    std::vector<std::size_t> path_; // ids below the root, outermost first
};

} // namespace tessera::ui::chart
