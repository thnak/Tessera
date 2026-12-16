// SPDX-License-Identifier: MIT
//
// Flexbox corpus, part 2: constraints (min/max, percent, aspect ratio), margins, padding and
// border, baseline alignment, nesting, direction, relative offsets and hidden items.

#include "parity_builders.hpp"
#include "parity_corpus.hpp"

#include <string>

namespace tessera::layout_parity {

namespace {

using ui::layout::LayoutInput;

LayoutInput row_of(Props extra, std::vector<LayoutInput> children, const char* width = "400px",
                   const char* height = "100px") {
    LayoutInput result =
        box({{"display", "flex"}, {"width", width}, {"height", height}}, std::move(children));
    for (const auto& [property, value] : extra) {
        result.style.set(property, value);
    }
    return result;
}

} // namespace

CorpusGroup flex_more_group() {
    CorpusGroup group{"flex_more", {}};
    auto& cases = group.cases;

    // min/max clamp the flexed size, both ways, and win over the explicit size.
    cases.push_back(
        single("minmax_width_clamps_grow", 400, 100,
               row_of({{"align-items", "flex-start"}},
                      {box({{"flex-grow", "1"}, {"max-width", "80px"}, {"height", "10px"}}),
                       box({{"flex-grow", "1"}, {"height", "10px"}}),
                       box({{"flex-grow", "1"}, {"min-width", "200px"}, {"height", "10px"}})})));
    cases.push_back(
        single("minmax_width_clamps_shrink", 200, 100,
               row_of({{"align-items", "flex-start"}},
                      {box({{"width", "150px"}, {"min-width", "120px"}, {"height", "10px"}}),
                       box({{"width", "150px"}, {"height", "10px"}})},
                      "200px")));
    cases.push_back(
        single("minmax_height_column", 100, 300,
               row_of({{"flex-direction", "column"}, {"align-items", "flex-start"}},
                      {box({{"flex-grow", "1"}, {"max-height", "60px"}, {"width", "20px"}}),
                       box({{"flex-grow", "1"}, {"min-height", "30px"}, {"width", "20px"}})},
                      "100px", "300px")));
    cases.push_back(
        single("minmax_explicit_size_loses", 400, 100,
               row_of({{"align-items", "flex-start"}},
                      {box({{"width", "300px"}, {"max-width", "100px"}, {"height", "10px"}}),
                       box({{"width", "10px"}, {"min-width", "70px"}, {"height", "10px"}})})));
    cases.push_back(
        single("minmax_percent", 400, 100,
               row_of({{"align-items", "flex-start"}},
                      {box({{"flex-grow", "1"}, {"max-width", "25%"}, {"height", "10px"}}),
                       box({{"flex-grow", "1"}, {"min-width", "50%"}, {"height", "10px"}})})));

    // Percentages resolve against the container's content box.
    cases.push_back(single("percent_sizes", 400, 200,
                           row_of({{"align-items", "flex-start"}},
                                  {box({{"width", "50%"}, {"height", "25%"}}),
                                   box({{"width", "10%"}, {"height", "50%"}})},
                                  "400px", "200px")));
    cases.push_back(single("percent_padding_margin", 400, 200,
                           row_of({{"align-items", "flex-start"}},
                                  {box({{"width", "100px"},
                                        {"height", "50px"},
                                        {"padding-left", "10%"},
                                        {"margin-left", "5%"},
                                        {"margin-top", "10%"}})},
                                  "400px", "200px")));
    cases.push_back(
        single("percent_in_auto_height_parent", 400, 200,
               box({{"display", "flex"}, {"flex-direction", "column"}, {"width", "400px"}},
                   {box({{"height", "50%"}, {"width", "50%"}}), box({{"height", "30px"}})})));

    // Aspect ratio derives the missing axis, and interacts with stretch and min/max.
    cases.push_back(single("aspect_ratio_from_width", 400, 200,
                           row_of({{"align-items", "flex-start"}},
                                  {box({{"width", "100px"}, {"aspect-ratio", "2"}}),
                                   box({{"width", "90px"}, {"aspect-ratio", "0.75"}})},
                                  "400px", "200px")));
    cases.push_back(
        single("aspect_ratio_from_height", 400, 200,
               row_of({{"align-items", "flex-start"}},
                      {box({{"height", "60px"}, {"aspect-ratio", "1.5"}})}, "400px", "200px")));
    cases.push_back(single(
        "aspect_ratio_stretch", 400, 100,
        row_of({{"align-items", "stretch"}}, {box({{"width", "50px"}, {"aspect-ratio", "1"}}),
                                              box({{"aspect-ratio", "2"}, {"height", "40px"}})})));
    cases.push_back(
        single("aspect_ratio_with_max", 400, 200,
               row_of({{"align-items", "flex-start"}},
                      {box({{"width", "300px"}, {"aspect-ratio", "2"}, {"max-height", "50px"}})},
                      "400px", "200px")));
    cases.push_back(
        single("aspect_ratio_grow", 400, 200,
               row_of({{"align-items", "flex-start"}},
                      {box({{"flex-grow", "1"}, {"aspect-ratio", "2"}}), sized("100px", "10px")},
                      "400px", "200px")));

    // Margins, including auto.
    cases.push_back(
        single("margin_auto_main_axis", 400, 100,
               row_of({{"align-items", "flex-start"}},
                      {box({{"width", "50px"}, {"height", "20px"}, {"margin-left", "auto"}}),
                       sized("50px", "20px")})));
    cases.push_back(single("margin_auto_both_axes", 400, 100,
                           row_of({}, {box({{"width", "50px"},
                                            {"height", "20px"},
                                            {"margin-left", "auto"},
                                            {"margin-right", "auto"},
                                            {"margin-top", "auto"},
                                            {"margin-bottom", "auto"}})})));
    cases.push_back(
        single("margin_fixed_and_negative", 400, 100,
               row_of({{"align-items", "flex-start"}},
                      {box({{"width", "50px"},
                            {"height", "20px"},
                            {"margin-left", "7px"},
                            {"margin-top", "3px"},
                            {"margin-right", "-5px"}}),
                       box({{"width", "50px"}, {"height", "20px"}, {"margin-left", "4px"}})})));

    // Box model.
    cases.push_back(single("padding_border_content_box", 400, 200,
                           row_of({{"padding-left", "10px"},
                                   {"padding-top", "6px"},
                                   {"border-left-width", "3px"},
                                   {"border-left-style", "solid"},
                                   {"border-top-width", "2px"},
                                   {"border-top-style", "solid"},
                                   {"align-items", "flex-start"}},
                                  {sized("50px", "20px")}, "400px", "200px")));
    cases.push_back(
        single("padding_border_border_box", 400, 200,
               row_of({{"box-sizing", "border-box"},
                       {"padding-left", "10px"},
                       {"padding-right", "14px"},
                       {"border-right-width", "4px"},
                       {"border-right-style", "solid"},
                       {"align-items", "flex-start"}},
                      {box({{"flex-grow", "1"}, {"height", "20px"}})}, "400px", "200px")));
    cases.push_back(single("border_box_child", 400, 200,
                           row_of({{"align-items", "flex-start"}},
                                  {box({{"box-sizing", "border-box"},
                                        {"width", "100px"},
                                        {"height", "50px"},
                                        {"padding-left", "20px"},
                                        {"padding-right", "20px"}})},
                                  "400px", "200px")));

    // Baseline alignment, stub measurer then the real face.
    for (const Measurer measurer : {Measurer::Stub, Measurer::Font}) {
        const std::string suffix = measurer == Measurer::Stub ? "_stub" : "_font";
        cases.push_back(
            single("baseline_text_sizes" + suffix, 400, 100,
                   row_of({{"align-items", "baseline"}}, {text({{"font-size", "12px"}}, "small"),
                                                          text({{"font-size", "32px"}}, "Large"),
                                                          text({{"font-size", "20px"}}, "Mid")}),
                   measurer));
        cases.push_back(
            single("baseline_self_in_flex_start" + suffix, 400, 100,
                   row_of({{"align-items", "flex-start"}},
                          {text({{"font-size", "16px"}}, "plain"),
                           text({{"font-size", "28px"}, {"align-self", "baseline"}}, "base"),
                           text({{"font-size", "10px"}, {"align-self", "baseline"}}, "tiny")}),
                   measurer));
    }
    cases.push_back(
        single("baseline_boxes_without_text", 400, 100,
               row_of({{"align-items", "baseline"}},
                      {sized("40px", "30px"), sized("40px", "50px"), sized("40px", "10px")})));
    cases.push_back(single(
        "baseline_nested_container", 400, 100,
        row_of({{"align-items", "baseline"}},
               {text({{"font-size", "14px"}}, "label"),
                box({{"display", "flex"}, {"align-items", "flex-end"}, {"padding-top", "9px"}},
                    {text({{"font-size", "30px"}}, "Big"), text({{"font-size", "11px"}}, "x")})})));

    // Nesting and constraints that travel through levels.
    cases.push_back(
        single("nested_three_levels", 400, 300,
               box({{"display", "flex"},
                    {"flex-direction", "column"},
                    {"width", "400px"},
                    {"height", "300px"}},
                   {box({{"height", "40px"}}),
                    box({{"flex-grow", "1"}, {"display", "flex"}},
                        {box({{"width", "80px"}}),
                         box({{"flex-grow", "1"},
                              {"display", "flex"},
                              {"flex-direction", "column"},
                              {"padding-left", "5px"}},
                             {box({{"flex-grow", "1"}}), box({{"height", "25px"}})})})})));
    cases.push_back(single("nested_content_sized_column", 400, 300,
                           box({{"display", "flex"},
                                {"flex-direction", "column"},
                                {"width", "400px"},
                                {"align-items", "flex-start"}},
                               {box({{"display", "flex"}, {"column-gap", "6px"}},
                                    {sized("30px", "20px"), sized("40px", "35px")}),
                                box({{"display", "flex"}, {"flex-direction", "column"}},
                                    {sized("60px", "10px"), sized("20px", "15px")})})));

    // Direction, relative offsets, hidden items, and a root with no size of its own.
    cases.push_back(
        single("direction_rtl", 400, 100,
               row_of({{"direction", "rtl"},
                       {"align-items", "flex-start"},
                       {"padding-left", "10px"},
                       {"padding-right", "30px"}},
                      {sized("50px", "20px"),
                       box({{"width", "70px"}, {"height", "20px"}, {"margin-left", "9px"}})})));
    cases.push_back(single("position_relative_offsets", 400, 100,
                           row_of({{"align-items", "flex-start"}}, {box({{"width", "50px"},
                                                                         {"height", "20px"},
                                                                         {"position", "relative"},
                                                                         {"left", "10px"},
                                                                         {"top", "7px"}}),
                                                                    box({{"width", "50px"},
                                                                         {"height", "20px"},
                                                                         {"position", "relative"},
                                                                         {"right", "4px"},
                                                                         {"bottom", "3px"}})})));
    cases.push_back(
        single("display_none_item", 400, 100,
               row_of({{"align-items", "flex-start"}},
                      {sized("50px", "20px"),
                       box({{"display", "none"}, {"width", "999px"}, {"height", "999px"}},
                           {sized("10px", "10px")}),
                       sized("60px", "20px")})));
    cases.push_back(
        single("root_auto_size_fills_viewport", 320, 240,
               box({{"display", "flex"}}, {box({{"flex-grow", "1"}}), box({{"width", "40px"}})})));
    cases.push_back(single(
        "root_content_sized_column", 320, 240,
        box({{"display", "flex"}, {"flex-direction", "column"}, {"align-items", "flex-start"}},
            {sized("90px", "30px"), sized("40px", "60px")})));
    cases.push_back(
        single("overflow_scroll_container", 200, 100,
               box({{"display", "flex"},
                    {"overflow-x", "scroll"},
                    {"width", "200px"},
                    {"height", "100px"},
                    {"align-items", "flex-start"}},
                   {box({{"width", "150px"}, {"height", "20px"}, {"flex-shrink", "0"}}),
                    box({{"width", "150px"}, {"height", "20px"}, {"flex-shrink", "0"}})})));
    return group;
}

} // namespace tessera::layout_parity
