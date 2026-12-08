// SPDX-License-Identifier: MIT
//
// TreeChart: a hierarchy / org chart whose nodes are real scene subtrees (docs/design/
// chart-companion-types.md section 3). The component owns a viewport node, a content node and one
// absolutely positioned wrapper per realized tree node; the wrapper carries the user's subtree
// (anything the builder returns: text, avatar, badge, button, with normal layout and input) and the
// tree semantics (role treeitem, aria-level, aria-expanded, aria-posinset/setsize, roving tab
// index). Positions come from layout_tree (chart_tree_layout.hpp); a collapse or expand tweens the
// rects with ChartTween under the chart animation options (reduced motion snaps); pan and zoom are
// one transform on the content node; nodes outside the viewport (plus a margin) are not built at
// all (the builder runs when a node enters the window and its subtree is dropped when it leaves).
//
// Placement is style driven (position absolute, left/top/width/height, one transform), so the
// ordinary layout and style passes place the nodes and the scene needs no special paint path.
// Node sizes come from the items: an app that wants them measured from the content measures the
// content with the layout engine and passes the sizes in (see the design note). Edges are returned
// as path shapes (edge_path); drawing them is the app's or a later slice's job.
//
// Ids: the viewport is id_base, the content id_base + 1 and the wrapper of item i id_base + 2 + i;
// ids inside user subtrees must not collide with that range. After release_root() the scene owns
// the nodes and this object only borrows them: keep the chart alive as long as the scene.
//
// Not thread safe; no clock: tick(dt_ms) is the only time input.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/chart/chart_tree_edge.hpp"
#include "tessera/ui/chart/chart_tree_layout.hpp"
#include "tessera/ui/chart/chart_tween.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace tessera::ui {
class FocusManager;
}

namespace tessera::ui::chart {

// Scene metadata is borrowed (the node stores string views), so every value the chart writes lives
// in storage it owns: a double-buffered text slot per changing style value (a write into the other
// buffer keeps the node's same-value check honest), and per-node number text. Defined in the .cpp.
struct TreeChartNodeText;

struct TreeChartItem {
    std::int32_t parent = kTreeNoParent; // index of the parent item; kTreeNoParent for the root
    float width = 120.0f;                // node box, in content pixels
    float height = 40.0f;
    bool expanded = true; // meaningful only for an item with children
    std::string label;    // accessible name (aria-label) of the node; keep it unchanged while shown
};

struct TreeChartOptions {
    TreeDirection direction = TreeDirection::TopToBottom;
    float sibling_gap = 16.0f;
    float level_gap = 48.0f;
    TreeEdgeStyle edge_style = TreeEdgeStyle::Curved;
    float min_zoom = 0.1f;
    float max_zoom = 4.0f;
    // View pixels around the viewport inside which nodes are still built.
    float window_margin = 64.0f;
    bool windowing = true;
    // Expand and collapse use dynamic_speed_ms and easing; reduced_motion or !enabled snaps.
    ChartAnimationOptions animation{};
    std::string label; // accessible name of the tree
};

// A value written to the scene: two buffers so the node always sees a different view when the text
// changes (it compares by content and the view is borrowed).
template<std::size_t N> struct TreeChartTextSlot {
    char text[2][N]{};
    unsigned char current = 1;
};

struct TreeChartView {
    float tx = 0.0f; // content origin in view pixels
    float ty = 0.0f;
    float scale = 1.0f;
};

class TreeChart {
public:
    using NodeBuilder = std::function<std::unique_ptr<Node>(std::size_t item)>;

    TreeChart(NodeId id_base, TreeChartOptions options, NodeBuilder builder);
    ~TreeChart();
    TreeChart(const TreeChart&) = delete;
    TreeChart& operator=(const TreeChart&) = delete;

    // Replaces the data. False (state unchanged) when the parent array is not one tree; see
    // layout_status(). Snaps to the new layout, keeps the view, and drops every realized node.
    bool set_items(std::vector<TreeChartItem> items);
    [[nodiscard]] TreeLayoutStatus layout_status() const noexcept {
        return status_;
    }
    // Changes direction, gaps or animation and re-lays out (tweened unless the animation snaps).
    void set_options(TreeChartOptions options);

    // The viewport size in view pixels (the root node gets that fixed size).
    void set_viewport(float width, float height);

    // The viewport node, ready to be added to a scene (ownership moves to the caller; the chart
    // keeps borrowing it). Null after the first call.
    [[nodiscard]] std::unique_ptr<Node> release_root() {
        return std::move(root_);
    }
    [[nodiscard]] Node* root() const noexcept {
        return root_ptr_;
    }
    // The wrapper of item i while it is realized, else null.
    [[nodiscard]] Node* node_for(std::size_t item) const noexcept;
    [[nodiscard]] std::size_t realized_count() const noexcept {
        return realized_count_;
    }
    [[nodiscard]] std::size_t size() const noexcept {
        return items_.size();
    }

    // Expand and collapse. Returns false for an out-of-range item or one without children.
    bool set_expanded(std::size_t item, bool expanded);
    bool toggle(std::size_t item);
    [[nodiscard]] bool expanded(std::size_t item) const noexcept;
    [[nodiscard]] bool has_children(std::size_t item) const noexcept;
    // Whether the item is shown by the layout (no collapsed ancestor).
    [[nodiscard]] bool shown(std::size_t item) const noexcept;

    // Advances the expand/collapse tween; true when something changed on screen. Idle when
    // animating() is false: no wake is needed.
    bool tick(double dt_ms);
    [[nodiscard]] bool animating() const noexcept {
        return tween_.is_active();
    }

    // Pan and zoom, in view pixels. Zoom keeps the point under (px, py) fixed and clamps to
    // [min_zoom, max_zoom].
    void set_view(const TreeChartView& view);
    void pan_by(float dx, float dy);
    void zoom_at(float factor, float px, float py);
    // Scales (never above max_zoom) and centres the whole visible tree with 'padding' view pixels.
    void fit_to_view(float padding = 16.0f);
    [[nodiscard]] const TreeChartView& view() const noexcept {
        return view_;
    }

    // Keyboard navigation of the tree pattern, mapped to the layout direction: the key towards the
    // children expands a collapsed node and otherwise moves to its first child, the key towards the
    // root moves to the parent, the two cross keys move between siblings, Home goes to the root,
    // End to the last shown node, Enter and Space toggle. Returns true when handled.
    bool handle_key(KeyCode key);
    [[nodiscard]] std::size_t active() const noexcept {
        return active_;
    }
    // Makes an item the roving-focus item (tab index 0), reveals it, and focuses it when a focus
    // manager is set. False for a node that is not shown.
    bool set_active(std::size_t item);
    void set_focus_manager(FocusManager* focus) noexcept {
        focus_ = focus;
    }

    // The item under a point in view pixels (topmost realized-or-not shown node), if any.
    [[nodiscard]] std::optional<std::size_t> hit_item(float vx, float vy) const;

    // The target layout (what the tween ends at) and the current, tweened rect of an item.
    [[nodiscard]] const TreeLayoutResult& layout() const noexcept {
        return layout_;
    }
    [[nodiscard]] rendering::rhi::Rect current_rect(std::size_t item) const noexcept;
    // The connector from an item's parent to the item at the current tweened positions; empty for
    // the root, an item that is not shown, or a bad index.
    [[nodiscard]] rendering::path::Path edge_path(std::size_t item) const;

    std::function<void(std::size_t item, bool expanded)> on_expanded_changed;
    std::function<void(std::size_t item)> on_active_changed;

private:
    void relayout(bool animate);
    void build_records(std::vector<ChartTweenRecord>& out) const;
    void sync_scene();
    void realize(std::size_t item);
    void unrealize(std::size_t item);
    void style_wrapper(std::size_t item, const rendering::rhi::Rect& rect, float opacity);
    void refresh_aria(std::size_t item);
    void apply_view();
    void reveal(std::size_t item);
    [[nodiscard]] std::size_t nearest_shown(std::size_t item) const noexcept;
    [[nodiscard]] bool move_active(std::size_t item);
    void update_tab_stops(std::size_t previous, std::size_t next);

    NodeId id_base_;
    TreeChartOptions options_;
    NodeBuilder builder_;
    std::unique_ptr<Node> root_;
    Node* root_ptr_ = nullptr;
    Node* content_ = nullptr;
    FocusManager* focus_ = nullptr;

    std::vector<TreeChartItem> items_;
    TreeLayoutStatus status_ = TreeLayoutStatus::Empty;
    TreeLayoutResult layout_;
    std::vector<std::uint32_t> first_; // children of i: kids_[first_[i] .. first_[i + 1])
    std::vector<std::int32_t> kids_;
    std::vector<std::uint32_t> sibling_pos_;
    ChartTween tween_;
    std::vector<ChartTweenRecord> records_;

    std::vector<std::unique_ptr<TreeChartNodeText>> text_; // per realized item
    TreeChartTextSlot<24> root_width_;
    TreeChartTextSlot<24> root_height_;
    TreeChartTextSlot<112> transform_text_;
    std::vector<Node*> realized_;
    std::vector<rendering::rhi::Rect> applied_rect_;
    std::vector<float> applied_opacity_;
    std::size_t realized_count_ = 0;

    TreeChartView view_;
    float viewport_w_ = 0.0f;
    float viewport_h_ = 0.0f;
    std::size_t active_ = 0;
};

} // namespace tessera::ui::chart
