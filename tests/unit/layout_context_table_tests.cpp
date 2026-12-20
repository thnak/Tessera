// SPDX-License-Identifier: MIT
//
// ADR-143 slice 6: the table formatting context through the context engine. The committed corpus
// (`tests/golden/layout/table.txt`) pins the same geometry the table engine produces; these cases
// compare by node id because the box walk emits source order while the yoga engine emitted rows
// before their cells. Rows, cells, groups, captions and structural columns must match; the table
// node's own box is compared only where no caption stacks (see docs/design/layout-contexts.md 8.3
// for the wrapper-box representation the swap still has to place).

#include "context/block_context.hpp"
#include "context/context_engine.hpp"
#include "context/dispatcher.hpp"
#include "context/layout_tree.hpp"
#include "context/table_context.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <cstdint>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace tessera::ui::layout;
using tessera::ui::layout::ctx::AvailableSpace;
using tessera::ui::layout::ctx::compute_block;
using tessera::ui::layout::ctx::compute_child_layout;
using tessera::ui::layout::ctx::compute_table;
using tessera::ui::layout::ctx::ContextEngine;
using tessera::ui::layout::ctx::ContextInput;
using tessera::ui::layout::ctx::ContextKind;
using tessera::ui::layout::ctx::LayoutNode;
using tessera::ui::layout::ctx::LayoutTree;
using tessera::ui::layout::ctx::RunMode;
using tessera::ui::layout::ctx::TablePart;
using tessera::ui::text::StubTextMeasurer;
using tessera::ui::text::TextMeasureCache;

using Props = std::initializer_list<std::pair<const char*, const char*>>;

int& failures() {
    static int count = 0;
    return count;
}

void check(bool condition, const std::string& message) {
    if (!condition) {
        ++failures();
        tessera::testing::err() << "layout_context_table: FAILED: " << message << "\n";
    }
}

LayoutInput box(Props props, std::vector<LayoutInput> children, std::uint64_t id) {
    LayoutInput input;
    input.id = id;
    for (const auto& [property, value] : props) {
        input.style.set(property, value);
    }
    input.children = std::move(children);
    return input;
}

LayoutInput cell(const char* width, const char* height, std::uint64_t id) {
    return box({{"display", "table-cell"}, {"width", width}, {"height", height}}, {}, id);
}

LayoutInput open_cell(const char* height, std::uint64_t id) {
    return box({{"display", "table-cell"}, {"height", height}}, {}, id);
}

LayoutInput row(std::vector<LayoutInput> cells, std::uint64_t id) {
    return box({{"display", "table-row"}}, std::move(cells), id);
}

LayoutInput table_of(Props extra, std::vector<LayoutInput> children, std::uint64_t id) {
    LayoutInput result = box({{"display", "table"}}, std::move(children), id);
    for (const auto& [property, value] : extra) {
        result.style.set(property, value);
    }
    return result;
}

// The corpus's shrink-to-fit host: a column flex container 400px wide starting at the left edge.
LayoutInput host(LayoutInput table, std::uint64_t id = 1) {
    std::vector<LayoutInput> children;
    children.push_back(std::move(table));
    return box({{"display", "flex"},
                {"flex-direction", "column"},
                {"align-items", "flex-start"},
                {"width", "400px"}},
               std::move(children), id);
}

struct Harness {
    std::shared_ptr<const StubTextMeasurer> measurer = std::make_shared<StubTextMeasurer>();
    TextMeasureCache cache{measurer, 1024};
    ContextEngine engine{cache};
};

std::map<std::uint64_t, rhi::Rect> by_id(const LayoutResult& result) {
    std::map<std::uint64_t, rhi::Rect> boxes;
    for (const LayoutBox& box_value : result.boxes) {
        boxes.emplace(box_value.id, box_value.bounds);
    }
    return boxes;
}

bool same_rect(const rhi::Rect& rect, float x, float y, float width, float height) {
    return rect.x == x && rect.y == y && rect.width == width && rect.height == height;
}

void expect_box(const std::map<std::uint64_t, rhi::Rect>& boxes, std::uint64_t id, float x, float y,
                float width, float height, const char* message) {
    const auto found = boxes.find(id);
    if (found == boxes.end()) {
        check(false, std::string(message) + ": no box for id " + std::to_string(id));
        return;
    }
    const rhi::Rect& rect = found->second;
    const bool same = same_rect(rect, x, y, width, height);
    if (!same) {
        tessera::testing::err() << "layout_context_table: " << message << " (id " << id
                                << "): expected " << x << "," << y << " " << width << "x" << height
                                << " got " << rect.x << "," << rect.y << " " << rect.width << "x"
                                << rect.height << "\n";
    }
    check(same, message);
}

// `auto_two_by_two` (tests/golden/layout/table.txt): cells are laid out through the dispatcher at
// their column width, rows and columns sized from their min/max content.
void auto_table_matches_corpus() {
    Harness harness;
    std::vector<LayoutInput> rows;
    rows.push_back(row({cell("50px", "20px", 4), cell("80px", "30px", 5)}, 3));
    rows.push_back(row({cell("60px", "10px", 7), cell("40px", "10px", 8)}, 6));
    const LayoutResult result = harness.engine.layout(host(table_of({}, std::move(rows), 2)),
                                                      LayoutViewport{400.0f, 300.0f});
    const auto boxes = by_id(result);
    expect_box(boxes, 1, 0.0f, 0.0f, 400.0f, 300.0f, "host fills the page");
    expect_box(boxes, 2, 0.0f, 0.0f, 140.0f, 40.0f, "table shrinks to its columns");
    expect_box(boxes, 3, 0.0f, 0.0f, 140.0f, 30.0f, "first row");
    expect_box(boxes, 6, 0.0f, 30.0f, 140.0f, 10.0f, "second row");
    expect_box(boxes, 4, 0.0f, 0.0f, 60.0f, 30.0f, "first cell takes its column width");
    expect_box(boxes, 5, 60.0f, 0.0f, 80.0f, 30.0f, "second cell keeps the content width");
    expect_box(boxes, 7, 0.0f, 30.0f, 60.0f, 10.0f, "third cell");
    expect_box(boxes, 8, 60.0f, 30.0f, 80.0f, 10.0f, "fourth cell");
}

// `colspan_and_rowspan_together`: a 2x2 span reserves its cells, the rows share its height and the
// following rows place around the reservation.
void spans_match_corpus() {
    Harness harness;
    std::vector<LayoutInput> rows;
    LayoutInput spanning = cell("120px", "20px", 4);
    spanning.set_col_span(2);
    spanning.set_row_span(2);
    rows.push_back(row({std::move(spanning), cell("30px", "10px", 5)}, 3));
    rows.push_back(row({cell("30px", "10px", 7)}, 6));
    rows.push_back(
        row({cell("40px", "10px", 9), cell("40px", "10px", 10), cell("30px", "10px", 11)}, 8));
    const LayoutResult result = harness.engine.layout(host(table_of({}, std::move(rows), 2)),
                                                      LayoutViewport{400.0f, 300.0f});
    const auto boxes = by_id(result);
    expect_box(boxes, 2, 0.0f, 0.0f, 150.0f, 30.0f, "table width from the widest row");
    expect_box(boxes, 4, 0.0f, 0.0f, 120.0f, 20.0f, "2x2 spanning cell");
    expect_box(boxes, 5, 120.0f, 0.0f, 30.0f, 10.0f, "cell beside the span");
    expect_box(boxes, 7, 120.0f, 10.0f, 30.0f, 10.0f, "cell pushed below the span");
    expect_box(boxes, 9, 0.0f, 20.0f, 60.0f, 10.0f, "first cell of the row past the span");
    expect_box(boxes, 10, 60.0f, 20.0f, 60.0f, 10.0f, "second cell");
    expect_box(boxes, 11, 120.0f, 20.0f, 30.0f, 10.0f, "third cell");
}

// `caption_top` / `caption_bottom`: captions stack outside the table box and the rows start below a
// top caption (or above a bottom one).
void captions_match_corpus() {
    for (const char* side : {"top", "bottom"}) {
        Harness harness;
        std::vector<LayoutInput> children;
        children.push_back(
            box({{"display", "table-caption"}, {"height", "12px"}, {"caption-side", side}}, {}, 3));
        children.push_back(row({cell("100px", "30px", 5)}, 4));
        const LayoutResult result = harness.engine.layout(
            host(table_of({}, std::move(children), 2)), LayoutViewport{400.0f, 300.0f});
        const auto boxes = by_id(result);
        const bool top = std::string(side) == "top";
        expect_box(boxes, 3, 0.0f, top ? 0.0f : 30.0f, 100.0f, 12.0f, "caption stacks outside");
        expect_box(boxes, 4, 0.0f, top ? 12.0f : 0.0f, 100.0f, 30.0f, "row beside the caption");
        expect_box(boxes, 5, 0.0f, top ? 12.0f : 0.0f, 100.0f, 30.0f, "cell beside the caption");
    }
}

// `collapsed_borders`: the table's own border pushes the row grid in, and the cells keep their
// column slots.
void collapsed_borders_match_corpus() {
    Harness harness;
    std::vector<LayoutInput> rows;
    rows.push_back(row({cell("50px", "20px", 4), cell("80px", "30px", 5)}, 3));
    rows.push_back(row({cell("60px", "10px", 7), cell("40px", "10px", 8)}, 6));
    const LayoutResult result =
        harness.engine.layout(host(table_of({{"border-collapse", "collapse"},
                                             {"border-left-width", "4px"},
                                             {"border-left-style", "solid"}},
                                            std::move(rows), 2)),
                              LayoutViewport{400.0f, 300.0f});
    const auto boxes = by_id(result);
    expect_box(boxes, 2, 0.0f, 0.0f, 144.0f, 40.0f, "table box includes its border");
    expect_box(boxes, 3, 4.0f, 0.0f, 140.0f, 30.0f, "row pushed in by the table border");
    expect_box(boxes, 6, 4.0f, 30.0f, 140.0f, 10.0f, "second row");
    expect_box(boxes, 4, 4.0f, 0.0f, 60.0f, 30.0f, "first cell after the border");
    expect_box(boxes, 5, 64.0f, 0.0f, 80.0f, 30.0f, "second cell");
}

// `column_widths`: `col` widths size the columns, the structural boxes are zero outside the
// collapse model, and the cells fill their columns.
void column_widths_match_corpus() {
    Harness harness;
    std::vector<LayoutInput> children;
    children.push_back(box({{"display", "table-column-group"}},
                           {box({{"display", "table-column"}, {"width", "70px"}}, {}, 4),
                            box({{"display", "table-column"}, {"width", "30px"}}, {}, 5)},
                           3));
    children.push_back(row({open_cell("10px", 7), open_cell("10px", 8)}, 6));
    const LayoutResult result = harness.engine.layout(host(table_of({}, std::move(children), 2)),
                                                      LayoutViewport{400.0f, 300.0f});
    const auto boxes = by_id(result);
    expect_box(boxes, 2, 0.0f, 0.0f, 100.0f, 10.0f, "table width from the column widths");
    expect_box(boxes, 7, 0.0f, 0.0f, 70.0f, 10.0f, "first column");
    expect_box(boxes, 8, 70.0f, 0.0f, 30.0f, 10.0f, "second column");
    expect_box(boxes, 3, 0.0f, 0.0f, 0.0f, 0.0f, "column group has no box outside collapse");
    expect_box(boxes, 4, 0.0f, 0.0f, 0.0f, 0.0f, "column has no box outside collapse");
    expect_box(boxes, 5, 0.0f, 0.0f, 0.0f, 0.0f, "second column has no box");
}

// The dispatcher's cache rule: a `PerformLayout` entry answers a `ComputeSize` query with the same
// key, so the second call costs a cache hit and no context run.
void measure_is_answered_from_the_layout_cache() {
    std::shared_ptr<const StubTextMeasurer> measurer = std::make_shared<StubTextMeasurer>();
    TextMeasureCache cache{measurer, 1024};
    LayoutTree tree;
    tree.set_context(ContextKind::Table, &compute_table);
    tree.set_context(ContextKind::Block, &compute_block);
    tree.set_text_cache(&cache);

    LayoutNode* table = tree.create(1);
    LayoutNode* row = tree.create(2);
    LayoutNode* cell_node = tree.create(3);
    tessera::ui::layout::ctx::ResolvedStyle table_style;
    table_style.width = Length::points(100.0f);
    table_style.height = Length::points(50.0f);
    tree.assign_style(*table, ContextKind::Table, table_style, 1);
    table->table_part = TablePart::Table;
    tessera::ui::layout::ctx::ResolvedStyle row_style;
    row_style.flex_direction = tessera::ui::layout::ctx::FlexDirection::Column;
    tree.assign_style(*row, ContextKind::Block, row_style, 2);
    row->table_part = TablePart::Row;
    tessera::ui::layout::ctx::ResolvedStyle cell_style;
    cell_style.flex_direction = tessera::ui::layout::ctx::FlexDirection::Column;
    cell_style.width = Length::points(40.0f);
    cell_style.height = Length::points(20.0f);
    tree.assign_style(*cell_node, ContextKind::Block, cell_style, 3);
    cell_node->table_part = TablePart::Cell;
    cell_node->table_flags = tessera::ui::layout::ctx::table_flags::kCellBaseline;

    LayoutNode* cell_array[] = {cell_node};
    tree.splice_children(*row, 0, 0, cell_array);
    LayoutNode* row_array[] = {row};
    tree.splice_children(*table, 0, 0, row_array);
    tree.set_root(table);

    ContextInput layout_input;
    layout_input.mode = RunMode::PerformLayout;
    layout_input.known.width = 100.0f;
    layout_input.known.height = 50.0f;
    layout_input.avail.width = AvailableSpace::definite(100.0f);
    layout_input.avail.height = AvailableSpace::definite(50.0f);
    const tessera::ui::layout::ctx::ContextOutput laid =
        compute_child_layout(tree, *table, layout_input);
    const auto computed =
        tree.counters().computed[tessera::ui::layout::ctx::kind_index(ContextKind::Table)];

    ContextInput measure_input = layout_input;
    measure_input.mode = RunMode::ComputeSize;
    const auto measured = compute_child_layout(tree, *table, measure_input);
    const auto hits =
        tree.counters().cache_hit[tessera::ui::layout::ctx::kind_index(ContextKind::Table)];
    const auto computed_after =
        tree.counters().computed[tessera::ui::layout::ctx::kind_index(ContextKind::Table)];

    check(laid.size.width == 100.0f && laid.size.height == 50.0f,
          "table box from the definite size");
    check(measured.size == laid.size, "the measure query returns the laid-out size");
    check(computed == 1 && computed_after == 1, "the measure query ran no table context");
    check(hits == 1, "the measure query was answered from the layout cache");
}

} // namespace

int main() {
    auto_table_matches_corpus();
    spans_match_corpus();
    captions_match_corpus();
    collapsed_borders_match_corpus();
    column_widths_match_corpus();
    measure_is_answered_from_the_layout_cache();
    if (failures() == 0) {
        tessera::testing::out() << "layout_context_table: all checks passed\n";
        return 0;
    }
    return 1;
}
