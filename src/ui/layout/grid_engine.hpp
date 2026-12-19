// SPDX-License-Identifier: MIT
//
// The CSS Grid subset engine (issue #249, docs/specs/grid-v1.md). Internal to src/ui/layout: UI
// code never includes this header, and `LayoutEngine` is its only caller. The engine owns track
// sizing, placement and alignment; it delegates item layout back to the caller through
// `GridItemLayouter`, so a grid item subtree is still laid out by the flex engine.

#pragma once

#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/style/layout/grid_values.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace tessera::ui::layout::detail {

// How a grid item is aligned inside its grid area. `Start`/`End` are logical (they mirror with
// `direction: rtl`); `Left`/`Right` are physical.
enum class GridAlign : std::uint8_t {
    Start,
    End,
    Center,
    Stretch,
    Left,
    Right,
};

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

// One item's border-box size, as measured by the layouter.
struct GridItemLayout {
    float width = 0.0f;
    float height = 0.0f;
    // Distance from the border box top to the first line's baseline, for an item whose
    // `vertical-align` is `baseline` and that has text; negative otherwise (a table cell then
    // aligns to the top, docs/design/table-layout.md section 3).
    float baseline = -1.0f;
};

// Lays out one item subtree in isolation with the item's border box at (0, 0). A negative
// `available_width`/`available_height` means unconstrained. The callback must not apply the item's
// own margins: the grid engine positions the border box and accounts for margins itself. When
// `boxes` is non-null the item's boxes are appended to it.
// `fill` (a table cell) makes the border box exactly the available size over the item's own size.
using GridItemLayoutFn = GridItemLayout (*)(void* context, const LayoutInput& item,
                                            float available_width, float available_height,
                                            bool fill, std::vector<LayoutBox>* boxes);

struct GridItemLayouter {
    GridItemLayoutFn fn = nullptr;
    void* context = nullptr;

    [[nodiscard]] GridItemLayout layout(const LayoutInput& item, float available_width,
                                        float available_height, std::vector<LayoutBox>* boxes,
                                        bool fill = false) const {
        return fn(context, item, available_width, available_height, fill, boxes);
    }
};

// The container's content box. A dimension that is not definite is sized to the grid's content.
struct GridContentBox {
    float width = 0.0f;
    float height = 0.0f;
    bool width_definite = true;
    bool height_definite = true;
    // The definite height is the table box's, so the captions come on top of it (CSS 17.4). Set
    // only by the measure callback for an authored table height; the placed pass receives the
    // wrapper's height, which already includes them.
    bool height_excludes_captions = false;
    // The fit-content probe's limit when the width is not definite (Yoga's `AtMost` mode). A grid
    // ignores it; a table shrinks to fit within it. Infinite when there is no limit.
    float max_width = std::numeric_limits<float>::infinity();
    // The containing block's content width, when the caller knows it: a table resolves percentage
    // padding against it (CSS 2.1 8.4), which decides the caption width. -1 when unknown; a grid
    // ignores it.
    float containing_width = -1.0f;
};

// Resolves a 1-based grid line to the 1-based track the line starts. A negative line counts back
// from the last line of the explicit grid (`-1` is the line after the last explicit track); 0 is
// `auto`. A negative line that resolves before the first track is clamped to it, so a hostile value
// cannot ask for a track index that does not exist.
[[nodiscard]] int resolve_grid_line(int line, int explicit_count);

// The min-content width of one item given its max-content layout. Shared with the table engine,
// which sizes a column from the same two contributions. `definite_width` is an authored fixed width
// (the item then is its own min-content).
[[nodiscard]] float item_min_content_width(const GridItemLayouter& layouter,
                                           const LayoutInput& item, const GridItemLayout& maximum,
                                           bool definite_width);

class GridEngine {
public:
    GridEngine(const LayoutInput& container, const LayoutViewport& viewport,
               const GridItemLayouter& layouter);

    // Runs track parsing, placement, track sizing and item positioning for `content`.
    void run(const GridContentBox& content);

    // The content-box size the grid needs. Used by the container's measure callback.
    [[nodiscard]] float content_width() const {
        return content_width_;
    }
    [[nodiscard]] float content_height() const {
        return content_height_;
    }

    // Appends the positioned item boxes, with the content-box origin at (origin_x, origin_y).
    void emit_boxes(float origin_x, float origin_y, std::vector<LayoutBox>& boxes) const;

private:
    struct Item {
        const LayoutInput* input = nullptr;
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
        std::size_t box_begin = 0;
        std::size_t box_end = 0;
    };

    struct Axis {
        // The parsed template when it holds a `repeat(auto-fill|auto-fit, ...)`, which `run`
        // expands once the container size is known (`expand_auto_repeat`).
        style::GridTemplate source;
        // The repeated tracks' first index and count, and whether empty ones collapse (auto-fit).
        std::size_t repeat_first = 0;
        std::size_t repeat_count = 0;
        bool collapse_empty = false;
        std::vector<style::GridTrack> explicit_tracks;
        // `grid-auto-columns`/`grid-auto-rows`, cycled over the tracks past `explicit_tracks`;
        // empty means every implicit track is `auto`.
        std::vector<style::GridTrack> auto_tracks;
        // The names of each explicit line (template names plus the `<area>-start`/`-end` lines).
        std::vector<std::vector<std::string>> line_names;
        // Explicit track count: the template list or the area grid, whichever is larger.
        int explicit_count = 0;
        std::vector<float> base;
        std::vector<float> growth_limit;
        // `fit-content()` limit per track, infinite when the track has none.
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

    void read_tracks();
    // `repeat(auto-fill|auto-fit, ...)` (issue #1305): fills `axis` with as many repetitions as fit
    // in `container_size` (one when it is not definite), then drops the empty repetitions of an
    // auto-fit after placement.
    void expand_auto_repeat(Axis& axis, float container_size, bool definite);
    void collapse_empty_repeats(Axis& axis, bool is_column);
    void read_areas();
    void resolve_named_lines();
    void place_items();
    void measure_items();
    void remeasure_heights_at_column_widths();
    void size_axis(Axis& axis, float container_size, bool definite, bool is_column,
                   GridContentAlign content_align);
    void position_items(float mirror_width);
    [[nodiscard]] float resolve_length(const style::GridTrackSize& size) const;
    [[nodiscard]] float resolve_breadth(const style::GridTrackSize& size, float container_size,
                                        bool definite, bool& content_based, bool& flexible) const;
    [[nodiscard]] float resolve_gap(const char* name, float percent_base) const;
    [[nodiscard]] bool has_definite_size(const LayoutInput& item, const char* property) const;
    [[nodiscard]] float contribution(const Item& item, bool is_column, bool maximum) const;

    const LayoutInput& container_;
    const LayoutViewport& viewport_;
    GridItemLayouter layouter_;
    std::vector<Item> items_;
    Axis columns_;
    Axis rows_;
    std::vector<LayoutBox> boxes_;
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

} // namespace tessera::ui::layout::detail
