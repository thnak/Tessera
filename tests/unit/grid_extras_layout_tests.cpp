// SPDX-License-Identifier: MIT
//
// The grid remainder of issue #1305 through the layout engine: implicit tracks from
// `grid-auto-columns`/`grid-auto-rows`, named lines, `grid-template-areas`, `fit-content()` and
// `dense` packing. Every expected box is derived from CSS Grid by hand
// (docs/specs/grid-v1.md); nothing here is read back from the implementation.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::ui::layout::LayoutBox;
using tessera::ui::layout::LayoutEngine;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "grid_extras: " << message << "\n";
    }
    return condition;
}

ComputedStyle style(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle result;
    for (const auto& [property, value] : values) {
        result.set(property, value);
    }
    return result;
}

LayoutInput node(std::uint64_t id, ComputedStyle computed, std::vector<LayoutInput> children = {}) {
    LayoutInput result;
    result.id = id;
    result.style = std::move(computed);
    result.children = std::move(children);
    return result;
}

LayoutInput text_node(std::uint64_t id, ComputedStyle computed, std::string text) {
    LayoutInput result;
    result.id = id;
    result.style = std::move(computed);
    result.set_text(std::move(text));
    return result;
}

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) <= 0.01f;
}

bool box_is(const LayoutResult& result, std::uint64_t id, float x, float y, float width,
            float height) {
    for (const LayoutBox& box : result.boxes) {
        if (box.id != id) {
            continue;
        }
        const bool matched = near(box.bounds.x, x) && near(box.bounds.y, y) &&
                             near(box.bounds.width, width) && near(box.bounds.height, height);
        if (!matched) {
            tessera::testing::err()
                << "  box " << id << " expected " << x << "," << y << " " << width << "x" << height
                << " got " << box.bounds.x << "," << box.bounds.y << " " << box.bounds.width << "x"
                << box.bounds.height << "\n";
        }
        return matched;
    }
    tessera::testing::err() << "  box " << id << " missing\n";
    return false;
}

ComputedStyle placed(const char* column, const char* row) {
    return style({{"grid-column", column}, {"grid-row", row}});
}

} // namespace

int main() {
    const LayoutEngine engine;

    // 1. `grid-auto-rows` cycles over the implicit rows: 30, 50, 30.
    const LayoutInput auto_rows =
        node(1,
             style({{"display", "grid"},
                    {"width", "200px"},
                    {"height", "300px"},
                    {"grid-template-columns", "100px 100px"},
                    {"grid-auto-rows", "30px 50px"}}),
             {node(2, {}), node(3, {}), node(4, {}), node(5, {}), node(6, {})});
    const LayoutResult auto_rows_result = engine.layout(auto_rows, LayoutViewport{200.0f, 300.0f});
    if (!expect(box_is(auto_rows_result, 2, 0, 0, 100, 30), "auto row 1 (30)") ||
        !expect(box_is(auto_rows_result, 4, 0, 30, 100, 50), "auto row 2 (50)") ||
        !expect(box_is(auto_rows_result, 6, 0, 80, 100, 30), "auto row 3 cycles back to 30")) {
        return 1;
    }

    // 2. `grid-auto-columns` sizes the implicit columns of a column flow. The explicit tracks come
    //    first: the first template column is 20px, the implicit ones cycle 40, 60.
    const LayoutInput auto_columns =
        node(10,
             style({{"display", "grid"},
                    {"width", "400px"},
                    {"height", "100px"},
                    {"grid-template-rows", "50px 50px"},
                    {"grid-template-columns", "20px"},
                    {"grid-auto-columns", "40px 60px"},
                    {"grid-auto-flow", "column"}}),
             {node(11, {}), node(12, {}), node(13, {}), node(14, {}), node(15, {})});
    const LayoutResult auto_columns_result =
        engine.layout(auto_columns, LayoutViewport{400.0f, 100.0f});
    if (!expect(box_is(auto_columns_result, 11, 0, 0, 20, 50), "explicit column 1") ||
        !expect(box_is(auto_columns_result, 13, 20, 0, 40, 50), "implicit column 2 is 40") ||
        !expect(box_is(auto_columns_result, 15, 60, 0, 60, 50), "implicit column 3 is 60")) {
        return 2;
    }

    // 3. Named lines: `[a] 100px [b] 100px [c]`.
    const LayoutInput lines =
        node(20,
             style({{"display", "grid"},
                    {"width", "200px"},
                    {"height", "100px"},
                    {"grid-template-columns", "[a] 100px [b] 100px [c]"},
                    {"grid-template-rows", "[top] 50px [mid] 50px [bottom]"}}),
             {node(21, placed("b / c", "top / mid")), node(22, placed("a / b", "mid / bottom")),
              node(23, placed("a / span 2", "bottom"))});
    const LayoutResult lines_result = engine.layout(lines, LayoutViewport{200.0f, 100.0f});
    if (!expect(box_is(lines_result, 21, 100, 0, 100, 50), "b / c, top / mid") ||
        !expect(box_is(lines_result, 22, 0, 50, 100, 50), "a / b, mid / bottom") ||
        // `bottom` is the last row line, so the item starts an implicit third row below the grid.
        !expect(box_is(lines_result, 23, 0, 100, 200, 0), "a / span 2 on the last line")) {
        return 3;
    }

    // 4. Repeated names count: `col 2` is the second line named col; `span col 2` counts names.
    const LayoutInput counted =
        node(30,
             style({{"display", "grid"},
                    {"width", "300px"},
                    {"height", "50px"},
                    {"grid-template-columns", "repeat(3, [col] 100px)"},
                    {"grid-template-rows", "50px"}}),
             {node(31, placed("col 2 / span 2", "1")), node(32, placed("1 / span col 2", "1"))});
    const LayoutResult counted_result = engine.layout(counted, LayoutViewport{300.0f, 50.0f});
    if (!expect(box_is(counted_result, 31, 100, 0, 200, 50), "col 2 / span 2") ||
        !expect(box_is(counted_result, 32, 0, 0, 200, 50),
                "1 / span col 2 ends on the second col")) {
        return 4;
    }

    // 5. `grid-template-areas` with tracks, and items placed by area name.
    const LayoutInput page = node(
        40,
        style({{"display", "grid"},
               {"width", "300px"},
               {"height", "170px"},
               {"grid-template-columns", "100px 200px"},
               {"grid-template-rows", "40px 100px 30px"},
               {"grid-template-areas", "\"header header\" \"sidebar main\" \"footer footer\""}}),
        {node(41, placed("footer", "footer")), node(42, placed("main", "main")),
         node(43, placed("sidebar", "sidebar")), node(44, placed("header", "header"))});
    const LayoutResult page_result = engine.layout(page, LayoutViewport{300.0f, 170.0f});
    if (!expect(box_is(page_result, 44, 0, 0, 300, 40), "header area") ||
        !expect(box_is(page_result, 43, 0, 40, 100, 100), "sidebar area") ||
        !expect(box_is(page_result, 42, 100, 40, 200, 100), "main area") ||
        !expect(box_is(page_result, 41, 0, 140, 300, 30), "footer area")) {
        return 5;
    }

    // 6. An area grid with no template tracks: the implicit tracks come from the auto sizes. An
    //    area name used on one axis only (`grid-column: main`) spans its columns.
    const LayoutInput areas_only =
        node(50,
             style({{"display", "grid"},
                    {"width", "300px"},
                    {"height", "80px"},
                    {"grid-auto-columns", "50px 100px"},
                    {"grid-auto-rows", "20px"},
                    {"grid-template-areas", "\"nav nav main\" \". . main\""}}),
             {node(51, placed("nav", "nav")), node(52, placed("main", "main"))});
    const LayoutResult areas_only_result = engine.layout(areas_only, LayoutViewport{300.0f, 80.0f});
    if (!expect(box_is(areas_only_result, 51, 0, 0, 150, 20), "nav spans columns 1-2 (50 + 100)") ||
        !expect(box_is(areas_only_result, 52, 150, 0, 50, 40), "main is column 3 (50), two rows")) {
        return 6;
    }

    // 7. Area names combine with line names: `main-start` and `main-end` are implicit lines.
    const LayoutInput implicit_lines = node(60,
                                            style({{"display", "grid"},
                                                   {"width", "200px"},
                                                   {"height", "50px"},
                                                   {"grid-template-columns", "100px 100px"},
                                                   {"grid-template-rows", "50px"},
                                                   {"grid-template-areas", "\"left right\""}}),
                                            {node(61, placed("right-start / right-end", "1")),
                                             node(62, placed("left-end / span 1", "1"))});
    const LayoutResult implicit_result =
        engine.layout(implicit_lines, LayoutViewport{200.0f, 50.0f});
    if (!expect(box_is(implicit_result, 61, 100, 0, 100, 50), "right-start / right-end") ||
        !expect(box_is(implicit_result, 62, 100, 0, 100, 50),
                "left-end is the line between areas")) {
        return 7;
    }

    // 8. fit-content(): the track is its max-content size capped at the limit, but never below
    //    its min-content size. "hello world" is 88px wide at max-content with the deterministic
    //    measurer.
    const auto fit_grid = [&](const char* columns) {
        return node(
            70,
            style({{"display", "grid"},
                   {"width", "300px"},
                   {"grid-template-columns", columns},
                   {"grid-template-rows", "20px"}}),
            {text_node(71, style({{"font-size", "16px"}, {"line-height", "20px"}}), "hello world"),
             node(72, {})});
    };
    const LayoutResult fit_capped =
        engine.layout(fit_grid("fit-content(60px) 1fr"), LayoutViewport{300.0f, 100.0f});
    const LayoutResult fit_roomy =
        engine.layout(fit_grid("fit-content(200px) 1fr"), LayoutViewport{300.0f, 100.0f});
    const LayoutResult fit_percent =
        engine.layout(fit_grid("fit-content(10%) 1fr"), LayoutViewport{300.0f, 100.0f});
    if (!expect(box_is(fit_capped, 71, 0, 0, 60, 20), "fit-content(60px) caps 88 at 60") ||
        !expect(box_is(fit_capped, 72, 60, 0, 240, 20), "1fr takes the rest after the cap") ||
        !expect(box_is(fit_roomy, 71, 0, 0, 88, 20), "fit-content(200px) is max-content") ||
        !expect(box_is(fit_roomy, 72, 88, 0, 212, 20), "1fr takes the rest after max-content") ||
        !expect(box_is(fit_percent, 71, 0, 0, 30, 20), "fit-content(10%) of 300 is 30")) {
        return 8;
    }
    // A fixed-width item is its own min-content, and `fit-content()` never goes below it.
    const LayoutInput fit_floor = node(75,
                                       style({{"display", "grid"},
                                              {"width", "300px"},
                                              {"grid-template-columns", "fit-content(100px) 1fr"},
                                              {"grid-template-rows", "20px"}}),
                                       {node(76, style({{"width", "150px"}})), node(77, {})});
    const LayoutResult fit_floor_result = engine.layout(fit_floor, LayoutViewport{300.0f, 100.0f});
    if (!expect(box_is(fit_floor_result, 76, 0, 0, 150, 20), "fit-content(100px) floors at 150") ||
        !expect(box_is(fit_floor_result, 77, 150, 0, 150, 20), "1fr takes the rest")) {
        return 8;
    }

    // 9. Dense packing backfills holes. Three columns: A spans two, B spans two, C spans one.
    //    Sparse: A (row 1, cols 1-2), B no longer fits row 1 so row 2, C follows B at (2, 3).
    //    Dense: C goes back to the hole at (1, 3).
    const auto packed = [&](const char* flow) {
        return node(80,
                    style({{"display", "grid"},
                           {"width", "300px"},
                           {"height", "100px"},
                           {"grid-template-columns", "100px 100px 100px"},
                           {"grid-template-rows", "50px 50px"},
                           {"grid-auto-flow", flow}}),
                    {node(81, style({{"grid-column", "span 2"}})),
                     node(82, style({{"grid-column", "span 2"}})), node(83, {})});
    };
    const LayoutResult sparse = engine.layout(packed("row"), LayoutViewport{300.0f, 100.0f});
    const LayoutResult dense = engine.layout(packed("row dense"), LayoutViewport{300.0f, 100.0f});
    const LayoutResult dense_only = engine.layout(packed("dense"), LayoutViewport{300.0f, 100.0f});
    if (!expect(box_is(sparse, 83, 200, 50, 100, 50), "sparse: C follows B") ||
        !expect(box_is(dense, 82, 0, 50, 200, 50), "dense: B stays in row 2") ||
        !expect(box_is(dense, 83, 200, 0, 100, 50), "dense: C backfills the hole in row 1") ||
        !expect(box_is(dense_only, 83, 200, 0, 100, 50), "`dense` alone is row dense")) {
        return 9;
    }

    // 10. Column dense: rows 2, items: A spans two rows, B spans two rows, C one row.
    const LayoutInput column_dense =
        node(90,
             style({{"display", "grid"},
                    {"width", "300px"},
                    {"height", "150px"},
                    {"grid-template-rows", "50px 50px 50px"},
                    {"grid-template-columns", "100px 100px"},
                    {"grid-auto-flow", "column dense"}}),
             {node(91, style({{"grid-row", "span 2"}})), node(92, style({{"grid-row", "span 2"}})),
              node(93, {})});
    const LayoutResult column_dense_result =
        engine.layout(column_dense, LayoutViewport{300.0f, 150.0f});
    if (!expect(box_is(column_dense_result, 92, 100, 0, 100, 100), "B takes column 2 (rows 1-2)") ||
        !expect(box_is(column_dense_result, 93, 0, 100, 100, 50), "C backfills (3, 1)")) {
        return 10;
    }

    // 11. An invalid value is ignored: the grid falls back to implicit `auto` tracks.
    const LayoutInput invalid_areas = node(100,
                                           style({{"display", "grid"},
                                                  {"width", "100px"},
                                                  {"height", "40px"},
                                                  {"grid-template-columns", "100px"},
                                                  {"grid-template-rows", "40px"},
                                                  {"grid-template-areas", "\"a b\" \"b a\""}}),
                                           {node(101, placed("a", "a"))});
    const LayoutResult invalid_result = engine.layout(invalid_areas, LayoutViewport{100.0f, 40.0f});
    // Unknown names land on implicit lines past the explicit grid (`a` has no lines), so the item
    // is placed after the single explicit column.
    if (!expect(box_is(invalid_result, 101, 100, 40, 0, 0),
                "an invalid area grid defines no areas")) {
        return 11;
    }

    tessera::testing::out() << "grid_extras: ok\n";
    return 0;
}
