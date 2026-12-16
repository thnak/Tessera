// SPDX-License-Identifier: MIT
//
// Flexbox corpus, part 1: the container and item longhands that decide main-axis sizing,
// wrapping, ordering, gaps and alignment. Every case is data only (see parity_corpus.hpp).

#include "parity_builders.hpp"
#include "parity_corpus.hpp"

#include <string>

namespace tessera::layout_parity {

namespace {

using ui::layout::LayoutInput;

// Five items of different sizes in a 400 px wide container, so wrapping and distribution have
// something to do.
std::vector<LayoutInput> five_items() {
    std::vector<LayoutInput> items;
    items.push_back(sized("120px", "30px"));
    items.push_back(sized("90px", "50px"));
    items.push_back(sized("150px", "20px"));
    items.push_back(sized("110px", "40px"));
    items.push_back(sized("60px", "25px"));
    return items;
}

LayoutInput flex_container(Props extra, std::vector<LayoutInput> children,
                           const char* width = "400px", const char* height = "200px") {
    LayoutInput result =
        box({{"display", "flex"}, {"width", width}, {"height", height}}, std::move(children));
    for (const auto& [property, value] : extra) {
        result.style.set(property, value);
    }
    return result;
}

} // namespace

CorpusGroup flex_group() {
    CorpusGroup group{"flex", {}};
    auto& cases = group.cases;

    cases.push_back(single("row_fixed_children", 400, 200,
                           flex_container({}, {sized("100px", "50px"), sized("50px", "80px")})));
    cases.push_back(single("row_grow_ratios", 400, 200,
                           flex_container({{"align-items", "flex-start"}},
                                          {box({{"flex-grow", "1"}, {"height", "40px"}}),
                                           box({{"flex-grow", "2"}, {"height", "40px"}}),
                                           box({{"width", "50px"}, {"height", "40px"}})})));
    // The overflow (140 px) shrinks the second item to 60 px, not to exactly zero: a shrink that
    // lands on an exact boundary (zero width) came out differently on Linux than on MSVC, so the
    // case avoids the edge (see docs/design/layout-parity-corpus.md, "Edges the corpus avoids").
    cases.push_back(
        single("row_shrink_overflow", 360, 100,
               flex_container({{"align-items", "flex-start"}},
                              {box({{"width", "200px"}, {"height", "20px"}}),
                               box({{"width", "200px"}, {"height", "20px"}, {"flex-shrink", "3"}}),
                               box({{"width", "100px"}, {"height", "20px"}, {"flex-shrink", "0"}})},
                              "360px", "100px")));
    cases.push_back(single(
        "row_basis_overrides_width", 400, 100,
        flex_container({{"align-items", "flex-start"}},
                       {box({{"width", "50px"}, {"flex-basis", "120px"}, {"height", "20px"}}),
                        box({{"flex-basis", "25%"}, {"flex-grow", "1"}, {"height", "20px"}})},
                       "400px", "100px")));
    cases.push_back(single(
        "row_grow_with_basis_zero", 400, 100,
        flex_container({{"align-items", "flex-start"}},
                       {box({{"flex-basis", "0px"}, {"flex-grow", "1"}, {"height", "10px"}}),
                        box({{"flex-basis", "0px"}, {"flex-grow", "3"}, {"height", "10px"}})},
                       "400px", "100px")));

    // Wrapping and the three line-distribution properties of a multi-line container.
    for (const char* align :
         {"flex-start", "center", "flex-end", "space-between", "space-around", "stretch"}) {
        cases.push_back(single(
            std::string("wrap_align_content_") + align, 400, 200,
            flex_container(
                {{"flex-wrap", "wrap"}, {"align-content", align}, {"align-items", "flex-start"}},
                five_items())));
    }
    cases.push_back(
        single("wrap_reverse", 400, 200,
               flex_container({{"flex-wrap", "wrap-reverse"}, {"align-items", "flex-start"}},
                              five_items())));
    cases.push_back(single("wrap_row_reverse", 400, 200,
                           flex_container({{"flex-wrap", "wrap"},
                                           {"flex-direction", "row-reverse"},
                                           {"align-items", "flex-start"}},
                                          five_items())));
    cases.push_back(
        single("wrap_grow_per_line", 400, 200,
               flex_container({{"flex-wrap", "wrap"}, {"align-items", "flex-start"}},
                              {box({{"width", "150px"}, {"height", "30px"}, {"flex-grow", "1"}}),
                               box({{"width", "150px"}, {"height", "30px"}, {"flex-grow", "2"}}),
                               box({{"width", "150px"}, {"height", "30px"}, {"flex-grow", "1"}}),
                               box({{"width", "50px"}, {"height", "30px"}})})));

    // order: visual order differs from source order; ties keep source order.
    cases.push_back(
        single("order_reorders_items", 400, 100,
               flex_container({{"align-items", "flex-start"}},
                              {box({{"width", "60px"}, {"height", "10px"}, {"order", "2"}}),
                               box({{"width", "70px"}, {"height", "20px"}}),
                               box({{"width", "80px"}, {"height", "30px"}, {"order", "-1"}}),
                               box({{"width", "90px"}, {"height", "40px"}, {"order", "2"}})},
                              "400px", "100px")));
    cases.push_back(
        single("order_with_wrap", 250, 200,
               flex_container({{"flex-wrap", "wrap"}, {"align-items", "flex-start"}},
                              {box({{"width", "100px"}, {"height", "20px"}, {"order", "3"}}),
                               box({{"width", "100px"}, {"height", "20px"}, {"order", "1"}}),
                               box({{"width", "100px"}, {"height", "20px"}, {"order", "2"}}),
                               box({{"width", "100px"}, {"height", "20px"}})},
                              "250px", "200px")));

    // Gaps.
    cases.push_back(
        single("gap_row", 400, 100,
               flex_container({{"column-gap", "12px"}, {"align-items", "flex-start"}},
                              {sized("50px", "20px"), sized("50px", "20px"), sized("50px", "20px")},
                              "400px", "100px")));
    cases.push_back(single("gap_wrap_both_axes", 300, 200,
                           flex_container({{"flex-wrap", "wrap"},
                                           {"column-gap", "10px"},
                                           {"row-gap", "7px"},
                                           {"align-items", "flex-start"}},
                                          five_items(), "300px", "200px")));
    cases.push_back(single("gap_column_with_grow", 200, 300,
                           flex_container({{"flex-direction", "column"}, {"row-gap", "9px"}},
                                          {box({{"flex-grow", "1"}}), box({{"flex-grow", "1"}}),
                                           box({{"height", "30px"}})},
                                          "200px", "300px")));
    cases.push_back(
        single("gap_with_space_between", 400, 100,
               flex_container({{"column-gap", "20px"},
                               {"justify-content", "space-between"},
                               {"align-items", "flex-start"}},
                              {sized("60px", "10px"), sized("60px", "10px"), sized("60px", "10px")},
                              "400px", "100px")));

    // justify-content and align-items over one fixed set of items.
    for (const char* justify :
         {"flex-start", "center", "flex-end", "space-between", "space-around", "space-evenly"}) {
        cases.push_back(single(
            std::string("justify_") + justify, 400, 100,
            flex_container({{"justify-content", justify}, {"align-items", "flex-start"}},
                           {sized("50px", "20px"), sized("70px", "20px"), sized("30px", "20px")},
                           "400px", "100px")));
    }
    for (const char* align : {"flex-start", "center", "flex-end", "stretch"}) {
        cases.push_back(single(std::string("align_items_") + align, 400, 100,
                               flex_container({{"align-items", align}},
                                              {box({{"width", "50px"}, {"height", "20px"}}),
                                               box({{"width", "50px"}, {"min-height", "10px"}}),
                                               box({{"width", "50px"}, {"height", "60px"}})},
                                              "400px", "100px")));
    }
    cases.push_back(single(
        "align_self_overrides", 400, 100,
        flex_container({{"align-items", "flex-start"}},
                       {box({{"width", "50px"}, {"height", "20px"}, {"align-self", "flex-end"}}),
                        box({{"width", "50px"}, {"height", "20px"}, {"align-self", "center"}}),
                        box({{"width", "50px"}, {"align-self", "stretch"}})},
                       "400px", "100px")));

    // Directions.
    cases.push_back(single("column_grow", 200, 300,
                           flex_container({{"flex-direction", "column"}},
                                          {box({{"height", "40px"}}), box({{"flex-grow", "1"}}),
                                           box({{"height", "40px"}, {"width", "80px"}})},
                                          "200px", "300px")));
    cases.push_back(
        single("column_reverse", 200, 300,
               flex_container({{"flex-direction", "column-reverse"}, {"align-items", "flex-start"}},
                              {sized("50px", "40px"), sized("60px", "30px")}, "200px", "300px")));
    cases.push_back(
        single("row_reverse_justify_end", 400, 100,
               flex_container({{"flex-direction", "row-reverse"},
                               {"justify-content", "flex-end"},
                               {"align-items", "flex-start"}},
                              {sized("50px", "20px"), sized("70px", "20px")}, "400px", "100px")));
    cases.push_back(single(
        "column_wrap", 300, 120,
        flex_container(
            {{"flex-direction", "column"}, {"flex-wrap", "wrap"}, {"align-items", "flex-start"}},
            {sized("40px", "50px"), sized("60px", "50px"), sized("30px", "50px"),
             sized("20px", "50px")},
            "300px", "120px")));
    return group;
}

} // namespace tessera::layout_parity
