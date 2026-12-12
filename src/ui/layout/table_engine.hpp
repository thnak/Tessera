// SPDX-License-Identifier: MIT
//
// The HTML/CSS table layout engine (issue #543, docs/design/table-layout.md, ADR-076). Internal to
// src/ui/layout like the grid engine: `LayoutEngine` reaches it through `run_grid`, a `display:
// table` container being a measured leaf whose subtree this engine lays out. It owns the table
// structure (groups, rows, cells, `colspan`/`rowspan`, columns), column sizing (auto and fixed
// layout), row sizing, `border-spacing`, `border-collapse`, captions and positioning; each cell
// subtree is laid out by the caller's `GridItemLayouter`, so a cell's content is still flex/block.

#pragma once

#include "grid_engine.hpp"
#include "tessera/ui/layout/layout_engine.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tessera::ui::layout::detail {

// True for `display: table` and `display: inline-table`.
[[nodiscard]] bool is_table_container(const style::ComputedStyle& style);

// One physical border side of a box in px (0 when its style paints nothing): 0 left, 1 top, 2
// right, 3 bottom. The collapse model reads it for the table and for every cell.
[[nodiscard]] float table_border_px(const style::ComputedStyle& style, int side,
                                    const LayoutViewport& viewport);

class TableEngine {
public:
    // `containing_width` is the containing block's content width, or negative when unknown: a
    // percentage padding resolves against it (CSS 2.1 8.4).
    TableEngine(const LayoutInput& container, const LayoutViewport& viewport,
                const GridItemLayouter& layouter, float containing_width);

    // Builds the structure, sizes columns and rows, and positions every box for `content`.
    void run(const GridContentBox& content);

    // The content-box size the table needs. Used by the container's measure callback.
    [[nodiscard]] float content_width() const {
        return content_width_;
    }
    [[nodiscard]] float content_height() const {
        return content_height_;
    }

    // The height the captions above and below the table box take. The table node is a wrapper box
    // (CSS 17.4) whose own border box sits between them, so the caller shrinks the box it emitted
    // for the table node by these.
    [[nodiscard]] float caption_top_height() const {
        return caption_top_;
    }
    [[nodiscard]] float caption_bottom_height() const {
        return caption_bottom_;
    }

    // Appends every positioned box (captions, groups, rows, cells and their subtrees), with the
    // content-box origin at (origin_x, origin_y).
    void emit_boxes(float origin_x, float origin_y, std::vector<LayoutBox>& boxes) const;

private:
    enum class Kind : std::uint8_t {
        Hidden,
        Caption,
        ColumnGroup,
        Column,
        HeaderGroup,
        BodyGroup,
        FooterGroup,
        Row,
        Cell,
        Other,
    };

    struct Cell {
        const LayoutInput* input = nullptr;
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
        const LayoutInput* input = nullptr; // null: an anonymous row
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
        const LayoutInput* input = nullptr; // null: the anonymous group of loose rows
        Kind kind = Kind::BodyGroup;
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
        const LayoutInput* input = nullptr;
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

    struct Hidden {
        const LayoutInput* input = nullptr;
        bool structural = false; // a `col`/`colgroup`: a box only in the collapse model
        int first_column = 0;    // structural: index of its first column
    };

    // table_model.cpp
    [[nodiscard]] static Kind classify(const LayoutInput& input);
    void build_model();
    void add_group(const LayoutInput& input, Kind kind);
    int add_row(const LayoutInput* input, int group, int bucket);
    void add_cell(const LayoutInput& input, int row);
    void add_columns(const LayoutInput& input, Kind kind);
    void finalize_order();
    void emit_structural(const Hidden& hidden, float width);
    [[nodiscard]] float column_border_for(const Cell& cell, int side) const;
    void place_cells();
    void read_style(float containing_width);

    // table_columns.cpp
    void measure_cells();
    void push_cells_from_row_borders();
    void size_columns(const GridContentBox& content);
    void size_columns_auto(float target);
    void size_columns_fixed(float target);
    void spread_spanning(bool maximum);
    void compute_overlaps();
    [[nodiscard]] float column_chrome() const;
    [[nodiscard]] float span_gap(int first, int span) const;
    [[nodiscard]] float span_width(int column, int span) const;

    // table_layout.cpp
    void compute_row_overlaps();
    void size_rows(const GridContentBox& content);
    void align_baselines();
    void position();
    [[nodiscard]] float row_chrome() const;
    [[nodiscard]] float row_span_gap(int first, int span) const;

    const LayoutInput& container_;
    const LayoutViewport& viewport_;
    GridItemLayouter layouter_;

    std::vector<Cell> cells_;
    std::vector<Row> rows_;
    std::vector<Group> groups_;
    std::vector<Caption> captions_;
    std::vector<Column> columns_;
    std::vector<Hidden> hidden_;
    std::vector<ColumnSpec> column_specs_; // from `col` elements, in column order
    std::vector<int> grid_;                // row * column_count -> cell index, or -1
    std::vector<float> column_overlap_;    // collapse: the shared border at each column boundary
    std::vector<float> row_overlap_;
    int column_count_ = 0;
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

    std::vector<LayoutBox> boxes_;
    float table_width_ = 0.0f;
    float caption_min_ = 0.0f;
    float content_width_ = 0.0f;
    float content_height_ = 0.0f;
};

} // namespace tessera::ui::layout::detail
