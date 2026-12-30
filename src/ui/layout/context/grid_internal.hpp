// SPDX-License-Identifier: MIT
//
// The grid formatting context (ADR-143 slice 5): a native port of the old-engine grid subset
// engine (`src/ui/layout/grid_*.cpp`) onto `LayoutTree`/`LayoutNode`. Track parsing stays in the
// style module (`style::GridParsedStyle`); this class owns placement, intrinsic sizing and item
// positioning, and reaches every item through `compute_child_layout`. Split across
// grid_context.cpp (entry, run order, positioning), grid_tracks.cpp (track sizing and the
// intrinsic contributions) and grid_placement.cpp (lines, areas, placement, auto-repeat).

#pragma once

#include "context/dispatcher.hpp"
#include "context/layout_tree.hpp"
#include "context/style_math.hpp"
#include "tessera/ui/style/computed/grid_style.hpp"
#include "tessera/ui/style/layout/grid_values.hpp"

#include <cstddef>
#include <limits>
#include <vector>

namespace tessera::ui::layout::ctx::grid_detail {

constexpr float kInfinity = std::numeric_limits<float>::infinity();

// How an item or the track grid is aligned. `Start`/`End` are logical (they mirror with RTL);
// `Left`/`Right` are physical. The resolved style only carries the logical forms today.
enum class GridAlign : std::uint8_t { Start, End, Center, Stretch, Left, Right };

// How the track grid is aligned inside the container when the tracks do not fill it.
enum class GridContentAlign : std::uint8_t {
    Start,
    End,
    Center,
    Stretch,
    SpaceBetween,
    SpaceAround,
    SpaceEvenly,
};

struct Item {
    LayoutNode* node = nullptr;
    style::GridLine column;
    style::GridLine row;
    GridAlign justify_self = GridAlign::Stretch;
    GridAlign align_self = GridAlign::Stretch;
    int column_start = 1;
    int column_span = 1;
    int row_start = 1;
    int row_span = 1;
    bool column_auto = true;
    bool row_auto = true;
    bool width_auto = true;
    bool height_auto = true;
    float margin_left = 0.0f;
    float margin_top = 0.0f;
    float margin_right = 0.0f;
    float margin_bottom = 0.0f;
    float min_content_width = 0.0f;
    float max_content_width = 0.0f;
    float max_content_height = 0.0f;
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

struct Axis {
    // The parsed template when it holds a `repeat(auto-fill|auto-fit, ...)`, which `run` expands
    // once the container size is known.
    style::GridTemplate source;
    std::size_t repeat_first = 0;
    std::size_t repeat_count = 0;
    bool collapse_empty = false;
    std::vector<style::GridTrack> explicit_tracks;
    std::vector<style::GridTrack> auto_tracks;
    std::vector<std::vector<std::string>> line_names;
    int explicit_count = 0;
    std::vector<float> base;
    std::vector<float> growth_limit;
    std::vector<float> fit_limit;
    std::vector<float> fr;
    std::vector<bool> content_based;
    std::vector<bool> auto_max;
    std::vector<float> offsets;
    float gap = 0.0f;
    float step = 0.0f;
    float total = 0.0f;
    int count = 0;
    bool needs_content = false;
};

// The container's content box. A dimension that is not definite is sized to the grid's content.
struct ContentBox {
    float width = 0.0f;
    float height = 0.0f;
    bool width_definite = true;
    bool height_definite = true;
    float max_width = kInfinity;
};

class GridLayout {
public:
    GridLayout(LayoutTree& tree, LayoutNode& node, RunMode mode);

    // Runs placement, track sizing and item positioning for `content`.
    void run(const ContentBox& content);

    [[nodiscard]] float content_width() const noexcept {
        return content_width_;
    }
    [[nodiscard]] float content_height() const noexcept {
        return content_height_;
    }

    // Distributes a block size larger than the content (a `min-height` bound the caller applies
    // after the first run) over the rows and re-places the items, the second old engine layout pass
    // a min-height container used to get. `mirror_width` is the one `run` used for RTL mirroring.
    void stretch_rows(float inner_height, float mirror_width);

    // Grid lanes (ADR-143 section 7): the lane axis is `columns_` and its track sizing is the same
    // `size_axis` the grid context uses. Items are measured once at their lane's width and placed
    // in the shortest lane (ties: the earliest); there is no row axis and no settle loop.
    void run_lanes(const ContentBox& content);

private:
    void read_tracks();
    void read_areas();
    void resolve_named_lines();
    void place_items();
    void measure_items();
    void remeasure_heights_at_column_widths();
    void size_axis(Axis& axis, float container_size, bool definite, bool is_column,
                   GridContentAlign content_align, bool use_item_contributions = true);
    void position_items(float mirror_width);
    void expand_auto_repeat(Axis& axis, float container_size, bool definite);
    void collapse_empty_repeats(Axis& axis, bool is_column);

    // Lays one item out through the dispatcher. A dimension passed negative is unconstrained.
    [[nodiscard]] ContextOutput layout_item(LayoutNode& item, float available_width,
                                            float available_height, bool perform_layout);
    // Gives an item with `aspect-ratio` and one auto dimension the dimension the ratio implies
    // (CSS Sizing 4 section 5), by writing `input.known`.
    void apply_aspect_ratio(LayoutNode& item, float available_width, ContextInput& input);
    [[nodiscard]] float resolve_length(const style::GridTrackSize& size) const;
    [[nodiscard]] float resolve_breadth(const style::GridTrackSize& size, float container_size,
                                        bool definite, bool& content_based, bool& flexible) const;
    [[nodiscard]] float resolve_gap(const Length& gap, float percent_base) const;
    [[nodiscard]] bool has_definite_size(const LayoutNode& item,
                                         style_math::Dimension dimension) const;
    [[nodiscard]] float contribution(const Item& item, bool is_column, bool maximum) const;
    [[nodiscard]] const style::GridParsedStyle& parsed() const noexcept {
        return node_.grid != nullptr ? *node_.grid : empty_;
    }
    [[nodiscard]] bool tracks_need_content(const std::vector<style::GridTrack>& tracks) const;

    LayoutTree& tree_;
    LayoutNode& node_;
    RunMode mode_ = RunMode::ComputeSize;
    style::GridParsedStyle empty_;
    std::vector<Item> items_;
    Axis columns_;
    Axis rows_;
    bool rtl_ = false;
    bool column_flow_ = false;
    bool dense_ = false;
    bool heights_measured_ = false;
    GridAlign justify_items_ = GridAlign::Stretch;
    GridAlign align_items_ = GridAlign::Stretch;
    GridContentAlign justify_content_ = GridContentAlign::Start;
    GridContentAlign align_content_ = GridContentAlign::Start;
    float content_width_ = 0.0f;
    float content_height_ = 0.0f;
};

[[nodiscard]] ContextOutput compute_grid(LayoutTree& tree, LayoutNode& node,
                                         const ContextInput& input);

// The grid lanes entry (ADR-143 slice 9): the same container box resolution as `compute_grid`,
// with `run_lanes` for the content and the tallest lane end as the block size.
[[nodiscard]] ContextOutput compute_grid_lanes(LayoutTree& tree, LayoutNode& node,
                                               const ContextInput& input);

} // namespace tessera::ui::layout::ctx::grid_detail
