// SPDX-License-Identifier: MIT
//
// `display: contents` hosts (ADR-136), absolute and fixed positioning, hidden subtrees, and
// subtree layout in isolation (`layout_subtree`).

#include "parity_builders.hpp"
#include "parity_corpus.hpp"

#include <string>

namespace tessera::layout_parity {

namespace {

using ui::layout::LayoutInput;

LayoutInput contents(std::vector<LayoutInput> children, std::uint64_t id = 0) {
    return box({{"display", "contents"}}, std::move(children), id);
}

LayoutInput positioned(Props props, std::vector<LayoutInput> children = {}) {
    LayoutInput result = box({{"position", "relative"}, {"width", "300px"}, {"height", "200px"}},
                             std::move(children));
    for (const auto& [property, value] : props) {
        result.style.set(property, value);
    }
    return result;
}

} // namespace

CorpusGroup contents_absolute_group() {
    CorpusGroup group{"contents_absolute", {}};
    auto& cases = group.cases;

    // display: contents looks through the host: its children are the parent's flex items.
    cases.push_back(single(
        "contents_children_join_parent_flex", 400, 100,
        box({{"display", "flex"},
             {"width", "400px"},
             {"height", "100px"},
             {"align-items", "flex-start"}},
            {sized("50px", "20px"),
             contents({box({{"flex-grow", "1"}, {"height", "20px"}}), sized("30px", "40px")}),
             sized("60px", "10px")})));
    cases.push_back(single(
        "contents_nested_hosts", 400, 100,
        box({{"display", "flex"}, {"width", "400px"}, {"height", "100px"}, {"column-gap", "5px"}},
            {contents({contents({box({{"flex-grow", "1"}})}), box({{"flex-grow", "2"}})}),
             box({{"width", "40px"}})})));
    cases.push_back(single("contents_component_root_in_column", 300, 300,
                           box({{"display", "flex"},
                                {"flex-direction", "column"},
                                {"width", "300px"},
                                {"height", "300px"}},
                               {box({{"height", "30px"}}),
                                contents({box({{"flex-grow", "1"}}, {box({{"height", "20px"}})})}),
                                box({{"height", "30px"}})})));
    cases.push_back(single("contents_with_wrap_and_gap", 300, 200,
                           box({{"display", "flex"},
                                {"flex-wrap", "wrap"},
                                {"width", "300px"},
                                {"column-gap", "10px"},
                                {"row-gap", "4px"},
                                {"align-items", "flex-start"}},
                               {contents({sized("120px", "20px"), sized("120px", "30px")}),
                                contents({sized("120px", "25px")}), sized("50px", "10px")})));
    cases.push_back(
        single("contents_text_child", 400, 100,
               box({{"display", "flex"}, {"align-items", "baseline"}, {"width", "400px"}},
                   {contents({text({{"font-size", "12px"}}, "host text")}),
                    text({{"font-size", "30px"}}, "big")}),
               Measurer::Stub));
    cases.push_back(single(
        "contents_in_block_and_grid", 400, 300,
        box({{"display", "block"}},
            {contents({box({{"height", "20px"}})}),
             box({{"display", "grid"}, {"grid-template-columns", "1fr 1fr"}, {"height", "60px"}},
                 {contents({box({}), box({})})})})));
    cases.push_back(single("contents_empty_and_hidden_siblings", 400, 100,
                           box({{"display", "flex"}, {"width", "400px"}},
                               {contents({}), box({{"display", "none"}}), sized("50px", "20px"),
                                contents({box({{"display", "none"}})})})));
    cases.push_back(single("contents_with_absolute_child", 400, 200,
                           positioned({{"width", "400px"}, {"display", "flex"}},
                                      {contents({box({{"position", "absolute"},
                                                      {"left", "10px"},
                                                      {"top", "20px"},
                                                      {"width", "30px"},
                                                      {"height", "30px"}}),
                                                 sized("60px", "40px")})})));

    // Absolute positioning against the nearest positioned ancestor.
    cases.push_back(single("absolute_insets_four_sides", 400, 300,
                           positioned({}, {box({{"position", "absolute"},
                                                {"left", "10px"},
                                                {"right", "20px"},
                                                {"top", "5px"},
                                                {"bottom", "15px"}})})));
    cases.push_back(single("absolute_right_bottom_sized", 400, 300,
                           positioned({}, {box({{"position", "absolute"},
                                                {"right", "8px"},
                                                {"bottom", "6px"},
                                                {"width", "50px"},
                                                {"height", "40px"}})})));
    cases.push_back(single("absolute_percent_insets_and_size", 400, 300,
                           positioned({}, {box({{"position", "absolute"},
                                                {"left", "10%"},
                                                {"top", "25%"},
                                                {"width", "50%"},
                                                {"height", "20%"}})})));
    cases.push_back(single(
        "absolute_static_position_in_flex", 400, 300,
        positioned({{"display", "flex"}, {"justify-content", "center"}, {"align-items", "center"}},
                   {box({{"position", "absolute"}, {"width", "40px"}, {"height", "20px"}}),
                    sized("60px", "30px")})));
    cases.push_back(single("absolute_auto_size_content", 400, 300,
                           positioned({}, {box({{"position", "absolute"},
                                                {"left", "5px"},
                                                {"top", "5px"},
                                                {"display", "flex"},
                                                {"column-gap", "4px"}},
                                               {sized("20px", "10px"), sized("30px", "25px")})})));
    cases.push_back(single("absolute_nested_containing_block", 400, 300,
                           positioned({}, {box({{"margin-left", "40px"},
                                                {"width", "100px"},
                                                {"height", "100px"},
                                                {"position", "relative"}},
                                               {box({{"position", "absolute"},
                                                     {"left", "5px"},
                                                     {"top", "6px"},
                                                     {"width", "10px"},
                                                     {"height", "10px"}})}),
                                           box({{"position", "absolute"},
                                                {"left", "5px"},
                                                {"top", "6px"},
                                                {"width", "10px"},
                                                {"height", "10px"}})})));
    cases.push_back(single("absolute_does_not_take_flex_space", 400, 100,
                           box({{"display", "flex"},
                                {"width", "400px"},
                                {"height", "100px"},
                                {"position", "relative"},
                                {"align-items", "flex-start"}},
                               {sized("50px", "20px"),
                                box({{"position", "absolute"},
                                     {"width", "999px"},
                                     {"height", "10px"},
                                     {"left", "0px"},
                                     {"top", "0px"}}),
                                box({{"flex-grow", "1"}, {"height", "20px"}})})));
    cases.push_back(single("fixed_against_viewport", 400, 300,
                           box({{"display", "flex"}, {"width", "400px"}, {"height", "300px"}},
                               {box({{"position", "fixed"},
                                     {"left", "7px"},
                                     {"bottom", "9px"},
                                     {"width", "30px"},
                                     {"height", "30px"}}),
                                box({{"flex-grow", "1"}})})));
    cases.push_back(single("absolute_margins_and_padding_parent", 400, 300,
                           positioned({{"padding-left", "20px"},
                                       {"padding-top", "10px"},
                                       {"border-left-width", "5px"},
                                       {"border-left-style", "solid"}},
                                      {box({{"position", "absolute"},
                                            {"left", "0px"},
                                            {"top", "0px"},
                                            {"margin-left", "7px"},
                                            {"width", "10px"},
                                            {"height", "10px"}})})));

    // Hidden.
    cases.push_back(single("hidden_subtree_zero_boxes", 400, 100,
                           box({{"display", "flex"}, {"width", "400px"}},
                               {box({{"display", "none"}, {"width", "50px"}},
                                    {sized("10px", "10px"), box({{"flex-grow", "1"}})}),
                                box({{"flex-grow", "1"}, {"height", "30px"}})})));

    // Subtree layout in isolation: ids are pre-order, so the nested container is node 3.
    {
        CorpusCase subtree = single(
            "subtree_nested_container", 400, 300,
            box({{"display", "flex"},
                 {"width", "400px"},
                 {"height", "300px"},
                 {"padding-left", "30px"}},
                {sized("40px", "40px"), box({{"display", "flex"},
                                             {"flex-direction", "column"},
                                             {"width", "120px"},
                                             {"margin-left", "11px"}},
                                            {box({{"height", "20px"}}), box({{"flex-grow", "1"}}),
                                             text({}, "subtree text")})}));
        subtree.subtree_id = 3;
        cases.push_back(std::move(subtree));
    }
    {
        CorpusCase subtree =
            single("subtree_grid_inside", 400, 300,
                   box({{"display", "flex"}, {"width", "400px"}, {"height", "300px"}},
                       {sized("40px", "40px"), box({{"display", "grid"},
                                                    {"grid-template-columns", "50px 1fr"},
                                                    {"grid-template-rows", "30px"},
                                                    {"width", "200px"}},
                                                   {box({}), box({})})}));
        subtree.subtree_id = 3;
        cases.push_back(std::move(subtree));
    }
    return group;
}

} // namespace tessera::layout_parity
