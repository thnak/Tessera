// SPDX-License-Identifier: MIT
//
// The table formatting context (ADR-143 slice 6): a port of the old-engine table engine
// (`src/ui/layout/table_*.cpp`, docs/design/table-layout.md) onto `LayoutTree`/`LayoutNode`. The
// structure (groups, rows, cells, columns and captions), column and row sizing, `border-spacing`,
// `border-collapse` and positioning are the same arithmetic; what changes is that every cell and
// caption is laid out through `compute_child_layout`, so its subtree comes from the dispatcher's
// cache and a nested table contributes its real intrinsic size. `anonymous_table.*` stays a
// pre-pass (`wrap_stray_table_parts`), as the ADR requires. Split across table_model.cpp (structure
// and cell placement), table_columns.cpp (column sizing), table_layout.cpp (row sizing and
// positioning) and table_context.cpp (the dispatch entry).

#pragma once

#include "context/dispatcher.hpp"
#include "context/layout_tree.hpp"
#include "context/style_math.hpp"

#include <cstdint>
#include <limits>
#include <vector>

namespace tessera::ui::layout::ctx::table_detail {

inline constexpr float kInfinity = std::numeric_limits<float>::infinity();
// The table model's cap on a span (the old engine's `kMaxSpan`).
inline constexpr int kMaxSpan = 1000;

// The container's content box. A dimension that is not definite is sized to the table's content.
struct ContentBox {
    float width = 0.0f;
    float height = 0.0f;
    bool width_definite = true;
    bool height_definite = true;
    // The definite height is the table box's, so the captions come on top of it (CSS 17.4).
    bool height_excludes_captions = false;
    // The fit-content probe's limit when the width is not definite (the old engine's `AtMost`
    // mode).
    float max_width = kInfinity;
    // The containing block's content width, for percentage padding; negative when unknown.
    float containing_width = -1.0f;
};

class TableLayout {
public:
    TableLayout(LayoutTree& tree, LayoutNode& node, RunMode mode, float containing_width);

    // Builds the structure, sizes columns and rows, and (on a full layout) positions every box.
    void run(const ContentBox& content);

    [[nodiscard]] float content_width() const noexcept {
        return content_width_;
    }
    [[nodiscard]] float content_height() const noexcept {
        return content_height_;
    }

private:
    struct Cell {
        LayoutNode* node = nullptr;
        int row = 0;
        int column = 0;
        int row_span = 1;
        int column_span = 1;
        float min_width = 0.0f;
        float max_width = 0.0f;
        float height = 0.0f;
        float fixed_width = -1.0f;      // an authored px width, or negative
        float percent_width = -1.0f;    // an authored percentage, or negative
        float border[4] = {0, 0, 0, 0}; // left, top, right, bottom (px, collapse model)
        float baseline = -1.0f; // `vertical-align: baseline` and text: first baseline, else < 0
        float baseline_shift = 0.0f; // extra top offset that lines the baseline up with the row's
        // Collapse model: how far a row or row-group border wider than the cell's own pushes the
        // cell's box in from its slot on each physical side (left, top, right, bottom).
        float push[4] = {0, 0, 0, 0};
    };

    struct Row {
        LayoutNode* node = nullptr; // null: an anonymous row
        int group = -1;
        int bucket = 1; // display order: 0 first header group, 1 the rest, 2 first footer group
        std::vector<int> cells;
        float specified_height = 0.0f;
        float border[4] = {0, 0, 0, 0}; // the row's own borders (collapse model)
        float baseline = 0.0f;          // the largest baseline of its baseline-aligned cells
        float y = 0.0f;
        float height = 0.0f;
    };

    struct Group {
        LayoutNode* node = nullptr; // null: the anonymous group of loose rows
        TablePart part = TablePart::RowGroup;
        int first_row = 0;
        int row_count = 0;
        float border[4] = {0, 0, 0, 0}; // the group's own borders (collapse model)
    };

    struct ColumnSpec {
        float fixed = -1.0f;
        float percent = -1.0f;
        // Collapse model: the physical borders (left, top, right, bottom) this column's `col` and
        // `colgroup` put on its cells. A group's left and right sit on its outermost columns only.
        float border[4] = {0, 0, 0, 0};
    };

    struct Caption {
        LayoutNode* node = nullptr;
        bool bottom = false;
        float height = 0.0f;
    };

    struct Column {
        float min_width = 0.0f;
        float max_width = 0.0f;
        float fixed_width = -1.0f;
        float percent_width = -1.0f;
        float width = 0.0f;
        float x = 0.0f;
    };

    // A `col` or `colgroup`, which holds no box of its own outside the collapse model.
    struct Structural {
        LayoutNode* node = nullptr;
        int first_column = 0;
        bool group = false;
    };

    // table_model.cpp
    [[nodiscard]] static TablePart part_of(const LayoutNode& node) noexcept;
    [[nodiscard]] static bool is_hidden(const LayoutNode& node) noexcept;
    void read_style();
    void build_model();
    void add_level(LayoutNode& parent);
    void add_table_child(LayoutNode& child);
    void add_group(LayoutNode& node, TablePart part);
    int add_row(LayoutNode* node, int group, int bucket);
    void add_cell(LayoutNode& node, int row);
    void add_columns(LayoutNode& node, bool group);
    void finalize_order();
    void place_cells();
    [[nodiscard]] float column_border_for(const Cell& cell, int side) const;

    // table_columns.cpp
    void measure_cells();
    void push_cells_from_row_borders();
    void size_columns(const ContentBox& content);
    void size_columns_auto(float target);
    void size_columns_fixed(float target);
    void spread_spanning(bool maximum);
    void compute_overlaps();
    [[nodiscard]] float column_chrome() const;
    [[nodiscard]] float span_gap(int first, int span) const;
    [[nodiscard]] float span_width(int column, int span) const;

    // table_layout.cpp
    void compute_row_overlaps();
    void size_rows(const ContentBox& content);
    void compute_row_geometry();
    void align_baselines();
    void position();
    void emit_structural(const Structural& structural);
    [[nodiscard]] float row_chrome() const;
    [[nodiscard]] float row_span_gap(int first, int span) const;

    // Cells, captions and intrinsic widths through the dispatcher. `fill` is the old layouter's
    // fill flag: the available dimensions are exact border-box sizes, and an authored size on the
    // other axis is read as border-box too (the old engine set `box-sizing: border-box`).
    [[nodiscard]] ContextOutput layout_item(LayoutNode& item, float available_width,
                                            float available_height, bool fill);
    [[nodiscard]] float min_content_width(LayoutNode& item, float maximum_width,
                                          bool definite_width);
    [[nodiscard]] float cell_baseline(const LayoutNode& cell);
    // The relative position a node's box gets inside its real parent for an engine-coordinate box.
    void place_node(LayoutNode& node, float engine_x, float engine_y, float width, float height);
    void zero_at_content_origin(LayoutNode& node);
    [[nodiscard]] Point parent_box_origin(const LayoutNode& node) const;
    static void clear_flags(LayoutNode& node) noexcept;

    LayoutTree& tree_;
    LayoutNode& node_;
    RunMode mode_ = RunMode::ComputeSize;
    float containing_width_ = -1.0f;

    std::vector<Cell> cells_;
    std::vector<Row> rows_;
    std::vector<Group> groups_;
    std::vector<Caption> captions_;
    std::vector<Column> columns_;
    std::vector<Structural> structural_;
    std::vector<LayoutNode*> hidden_;
    std::vector<ColumnSpec> column_specs_; // from `col` elements, in column order
    std::vector<int> grid_;                // row * column_count -> cell index, or -1
    std::vector<float> column_overlap_;    // collapse: the shared border at each column boundary
    std::vector<float> row_overlap_;
    int column_count_ = 0;
    int loose_group_ = -1; // the anonymous group a run of loose rows shares
    bool seen_header_ = false;
    bool seen_footer_ = false;

    float spacing_x_ = 0.0f;
    float spacing_y_ = 0.0f;
    bool collapse_ = false;
    bool fixed_layout_ = false;
    bool rtl_ = false;
    float table_border_[4] = {0, 0, 0, 0};
    float inset_[4] = {0, 0, 0, 0}; // padding + border of the table box: left, top, right, bottom
    float caption_top_ = 0.0f;
    float caption_bottom_ = 0.0f;

    float table_width_ = 0.0f;
    float caption_min_ = 0.0f;
    float rows_end_ = 0.0f;
    float content_width_ = 0.0f;
    float content_height_ = 0.0f;
};

[[nodiscard]] ContextOutput compute_table(LayoutTree& tree, LayoutNode& node,
                                          const ContextInput& input);

} // namespace tessera::ui::layout::ctx::table_detail
