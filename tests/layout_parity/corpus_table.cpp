// SPDX-License-Identifier: MIT
//
// Table corpus: auto and fixed layout, spacing and collapsed borders, `colspan`/`rowspan`, row
// groups and their reordering, captions, columns, anonymous boxes, alignment, nesting and tables
// inside other formatting contexts.

#include "parity_builders.hpp"
#include "parity_corpus.hpp"

#include <string>

namespace tessera::layout_parity {

namespace {

using ui::layout::LayoutInput;

LayoutInput cell(const char* width, const char* height) {
    return box({{"display", "table-cell"}, {"width", width}, {"height", height}});
}

LayoutInput open_cell(const char* height = "10px") {
    return box({{"display", "table-cell"}, {"height", height}});
}

LayoutInput text_cell(const char* content, bool wrap = false) {
    return text({{"display", "table-cell"}}, content, wrap);
}

LayoutInput spanning(LayoutInput c, std::uint32_t columns, std::uint32_t rows) {
    c.set_col_span(columns);
    c.set_row_span(rows);
    return c;
}

LayoutInput tr(std::vector<LayoutInput> cells) {
    return box({{"display", "table-row"}}, std::move(cells));
}

LayoutInput group_of(const char* display, std::vector<LayoutInput> rows) {
    return box({{"display", display}}, std::move(rows));
}

// A shrink-to-fit host, as a block parent gives a table.
LayoutInput host(LayoutInput table, const char* width = "400px") {
    std::vector<LayoutInput> children;
    children.push_back(std::move(table));
    return box({{"display", "flex"},
                {"flex-direction", "column"},
                {"align-items", "flex-start"},
                {"width", width}},
               std::move(children));
}

LayoutInput table_of(Props extra, std::vector<LayoutInput> children) {
    LayoutInput result = box({{"display", "table"}}, std::move(children));
    for (const auto& [property, value] : extra) {
        result.style.set(property, value);
    }
    return result;
}

std::vector<LayoutInput> two_by_two() {
    std::vector<LayoutInput> rows;
    rows.push_back(tr({cell("50px", "20px"), cell("80px", "30px")}));
    rows.push_back(tr({cell("60px", "10px"), cell("40px", "10px")}));
    return rows;
}

} // namespace

CorpusGroup table_group() {
    CorpusGroup group{"table", {}};
    auto& cases = group.cases;

    cases.push_back(single("auto_two_by_two", 400, 300, host(table_of({}, two_by_two()))));
    cases.push_back(single("border_spacing", 400, 300,
                           host(table_of({{"border-spacing", "6px"}}, two_by_two()))));
    cases.push_back(single("border_spacing_two_values", 400, 300,
                           host(table_of({{"border-spacing", "4px 9px"}}, two_by_two()))));
    cases.push_back(single("collapsed_borders", 400, 300,
                           host(table_of({{"border-collapse", "collapse"},
                                          {"border-left-width", "4px"},
                                          {"border-left-style", "solid"}},
                                         two_by_two()))));
    cases.push_back(single("fixed_layout_width", 400, 300,
                           host(table_of({{"table-layout", "fixed"}, {"width", "300px"}}, [] {
                               std::vector<LayoutInput> rows;
                               rows.push_back(
                                   tr({cell("100px", "10px"), open_cell(), open_cell()}));
                               rows.push_back(tr({open_cell(), open_cell(), open_cell()}));
                               return rows;
                           }()))));
    cases.push_back(
        single("percent_width_table", 400, 300, host(table_of({{"width", "100%"}}, two_by_two()))));
    cases.push_back(single("colspan", 400, 300, host(table_of({}, [] {
                               std::vector<LayoutInput> rows;
                               rows.push_back(tr({spanning(cell("200px", "10px"), 2, 1)}));
                               rows.push_back(tr({open_cell(), open_cell()}));
                               return rows;
                           }()))));
    cases.push_back(
        single("rowspan", 400, 300, host(table_of({}, [] {
                   std::vector<LayoutInput> rows;
                   rows.push_back(tr({spanning(cell("40px", "50px"), 1, 2), cell("30px", "10px")}));
                   rows.push_back(tr({cell("30px", "10px")}));
                   return rows;
               }()))));
    cases.push_back(single(
        "colspan_and_rowspan_together", 400, 300, host(table_of({}, [] {
            std::vector<LayoutInput> rows;
            rows.push_back(tr({spanning(cell("120px", "20px"), 2, 2), cell("30px", "10px")}));
            rows.push_back(tr({cell("30px", "10px")}));
            rows.push_back(tr({cell("40px", "10px"), cell("40px", "10px"), cell("30px", "10px")}));
            return rows;
        }()))));
    cases.push_back(
        single("rowspan_to_group_end", 400, 300, host(table_of({}, [] {
                   std::vector<LayoutInput> groups;
                   std::vector<LayoutInput> rows;
                   rows.push_back(tr({spanning(cell("30px", "10px"), 1, 0), cell("30px", "10px")}));
                   rows.push_back(tr({cell("30px", "10px")}));
                   rows.push_back(tr({cell("30px", "10px")}));
                   groups.push_back(group_of("table-row-group", std::move(rows)));
                   return groups;
               }()))));
    cases.push_back(
        single("row_groups_reordered", 400, 300, host(table_of({}, [] {
                   std::vector<LayoutInput> groups;
                   groups.push_back(group_of("table-footer-group", {tr({cell("20px", "10px")})}));
                   groups.push_back(group_of("table-row-group", {tr({cell("20px", "12px")})}));
                   groups.push_back(group_of("table-header-group", {tr({cell("20px", "14px")})}));
                   return groups;
               }()))));
    for (const char* side : {"top", "bottom"}) {
        cases.push_back(single(std::string("caption_") + side, 400, 300, host(table_of({}, [side] {
                                   std::vector<LayoutInput> kids;
                                   kids.push_back(box({{"display", "table-caption"},
                                                       {"height", "12px"},
                                                       {"caption-side", side}}));
                                   kids.push_back(tr({cell("100px", "30px")}));
                                   return kids;
                               }()))));
    }
    cases.push_back(
        single("caption_text_wraps_to_table_width", 400, 300,
               host(table_of({},
                             [] {
                                 std::vector<LayoutInput> kids;
                                 kids.push_back(text({{"display", "table-caption"}},
                                                     "a caption long enough to wrap over the table",
                                                     true));
                                 kids.push_back(tr({cell("90px", "20px")}));
                                 return kids;
                             }()),
                    "400px"),
               Measurer::Font));
    cases.push_back(single("column_widths", 400, 300, host(table_of({}, [] {
                               std::vector<LayoutInput> kids;
                               kids.push_back(
                                   box({{"display", "table-column-group"}},
                                       {box({{"display", "table-column"}, {"width", "70px"}}),
                                        box({{"display", "table-column"}, {"width", "30px"}})}));
                               kids.push_back(tr({open_cell(), open_cell()}));
                               return kids;
                           }()))));
    cases.push_back(single("anonymous_cells_and_rows", 400, 300, host(table_of({}, [] {
                               std::vector<LayoutInput> kids;
                               kids.push_back(cell("40px", "10px"));
                               kids.push_back(cell("50px", "10px"));
                               kids.push_back(tr({cell("20px", "10px")}));
                               return kids;
                           }()))));
    cases.push_back(
        single("vertical_align_cells", 400, 300, host(table_of({}, [] {
                   std::vector<LayoutInput> rows;
                   rows.push_back(
                       tr({box({{"display", "table-cell"}, {"width", "30px"}, {"height", "60px"}}),
                           box({{"display", "table-cell"},
                                {"width", "30px"},
                                {"height", "10px"},
                                {"vertical-align", "middle"}}),
                           box({{"display", "table-cell"},
                                {"width", "30px"},
                                {"height", "10px"},
                                {"vertical-align", "bottom"}})}));
                   return rows;
               }()))));
    cases.push_back(single("cell_padding_and_border", 400, 300, host(table_of({}, [] {
                               std::vector<LayoutInput> rows;
                               rows.push_back(tr({box({{"display", "table-cell"},
                                                       {"width", "40px"},
                                                       {"height", "10px"},
                                                       {"padding-left", "6px"},
                                                       {"padding-top", "4px"},
                                                       {"border-left-width", "2px"},
                                                       {"border-left-style", "solid"}}),
                                                  cell("30px", "10px")}));
                               return rows;
                           }()))));
    cases.push_back(single("text_cells_stub", 400, 300, host(table_of({}, [] {
                               std::vector<LayoutInput> rows;
                               rows.push_back(tr({text_cell("Name"), text_cell("Quantity")}));
                               rows.push_back(tr({text_cell("Widget"), text_cell("12")}));
                               return rows;
                           }()))));
    cases.push_back(single(
        "text_cells_font_wrap", 400, 300,
        host(table_of({{"width", "220px"}},
                      [] {
                          std::vector<LayoutInput> rows;
                          rows.push_back(
                              tr({text_cell("Description of the item", true), text_cell("Price")}));
                          rows.push_back(
                              tr({text_cell("Brass fitting, threaded", true), text_cell("4.50")}));
                          return rows;
                      }()),
             "400px"),
        Measurer::Font));
    cases.push_back(single("empty_cells_and_short_rows", 400, 300, host(table_of({}, [] {
                               std::vector<LayoutInput> rows;
                               rows.push_back(tr({open_cell(), open_cell(), open_cell()}));
                               rows.push_back(tr({open_cell()}));
                               rows.push_back(tr({}));
                               return rows;
                           }()))));
    cases.push_back(
        single("nested_table", 400, 300, host(table_of({}, [] {
                   std::vector<LayoutInput> rows;
                   std::vector<LayoutInput> inner_rows;
                   inner_rows.push_back(tr({cell("20px", "10px"), cell("20px", "10px")}));
                   std::vector<LayoutInput> outer_cells;
                   outer_cells.push_back(
                       box({{"display", "table-cell"}}, {table_of({}, std::move(inner_rows))}));
                   outer_cells.push_back(cell("30px", "25px"));
                   rows.push_back(tr(std::move(outer_cells)));
                   return rows;
               }()))));
    cases.push_back(
        single("table_in_flex_row", 400, 300,
               box({{"display", "flex"},
                    {"width", "400px"},
                    {"height", "100px"},
                    {"align-items", "flex-start"}},
                   {table_of({}, two_by_two()), box({{"flex-grow", "1"}, {"height", "20px"}})})));
    cases.push_back(single(
        "table_with_padding_and_margin", 400, 300,
        host(table_of({{"padding-left", "8px"}, {"margin-left", "5px"}, {"border-spacing", "3px"}},
                      two_by_two()))));
    return group;
}

} // namespace tessera::layout_parity
