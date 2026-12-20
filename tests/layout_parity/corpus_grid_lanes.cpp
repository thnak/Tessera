// SPDX-License-Identifier: MIT
//
// Grid lanes corpus (ADR-143 slice 9): the acceptance cases for the fourth formatting context as a
// committed snapshot. Lane widths from a fixed list and from `repeat(auto-fill/auto-fit, ...)`,
// equal and mixed item heights, the two gaps, `order`-then-source placement, an absolute child, and
// both nesting directions (grid lanes inside a grid track, a grid inside a grid lanes item). The
// root cases set `min-height: 0` so the page's min-height fill does not hide the content height.

#include "parity_builders.hpp"
#include "parity_corpus.hpp"

#include <string>
#include <utility>
#include <vector>

namespace tessera::layout_parity {

namespace {

using ui::layout::LayoutInput;

LayoutInput lanes(Props extra, std::vector<LayoutInput> children, const char* width = "400px") {
    LayoutInput result = box({{"display", "grid-lanes"}, {"width", width}, {"min-height", "0px"}},
                             std::move(children));
    for (const auto& [property, value] : extra) {
        result.style.set(property, value);
    }
    return result;
}

LayoutInput cell(const char* height) {
    return box({{"height", height}});
}

std::vector<LayoutInput> cells(int count, const char* height) {
    std::vector<LayoutInput> out;
    for (int i = 0; i < count; ++i) {
        out.push_back(cell(height));
    }
    return out;
}

} // namespace

CorpusGroup grid_lanes_group() {
    CorpusGroup group{"grid_lanes", {}};
    auto& cases = group.cases;

    cases.push_back(
        single("equal_heights", 300, 200,
               lanes({{"grid-template-columns", "100px 100px 100px"}}, cells(3, "40px"), "300px")));
    cases.push_back(
        single("mixed_heights", 300, 200,
               lanes({{"grid-template-columns", "100px 100px 100px"}},
                     {cell("40px"), cell("80px"), cell("60px"), cell("30px")}, "300px")));
    cases.push_back(single(
        "gaps", 210, 200,
        lanes(
            {{"grid-template-columns", "100px 100px"}, {"column-gap", "10px"}, {"row-gap", "5px"}},
            cells(3, "40px"), "210px")));
    cases.push_back(single(
        "auto_fill_lanes", 450, 200,
        lanes({{"grid-template-columns", "repeat(auto-fill, 100px)"}, {"column-gap", "10px"}},
              cells(5, "40px"), "450px")));
    // Two items in a five-lane auto-fit: the empty trailing repetitions collapse, so the content
    // width is two lanes and one gap.
    cases.push_back(
        single("auto_fit_lanes_collapse", 450, 200,
               lanes({{"grid-template-columns", "repeat(auto-fit, 100px)"}, {"column-gap", "10px"}},
                     cells(2, "40px"), "450px")));
    // A grid lanes container inside a fixed grid track, with the row sized by the lanes content.
    cases.push_back(single(
        "grid_lanes_in_grid_track", 300, 200,
        box({{"display", "grid"},
             {"width", "200px"},
             {"min-height", "0px"},
             {"grid-template-columns", "200px"},
             {"grid-template-rows", "auto"}},
            {lanes({{"grid-template-columns", "100px 100px"}}, cells(2, "30px"), "200px")})));
    // A grid inside a grid lanes item: the lane width is the grid's containing block.
    cases.push_back(single("grid_in_grid_lanes_item", 300, 200,
                           lanes({{"grid-template-columns", "100px 100px"}},
                                 {box({{"display", "grid"},
                                       {"grid-template-columns", "50px 50px"},
                                       {"grid-template-rows", "auto"}},
                                      cells(2, "20px")),
                                  cell("10px")},
                                 "200px")));
    // The absolute child is out of flow and takes no lane (ADR-143 delta D2, shared with grid).
    cases.push_back(single("absolute_child", 200, 100,
                           box({{"display", "grid-lanes"},
                                {"width", "200px"},
                                {"height", "100px"},
                                {"position", "relative"},
                                {"grid-template-columns", "100px 100px"}},
                               {cell("20px"),
                                box({{"position", "absolute"},
                                     {"left", "5px"},
                                     {"top", "7px"},
                                     {"width", "30px"},
                                     {"height", "30px"}}),
                                cell("20px")})));

    return group;
}

} // namespace tessera::layout_parity
