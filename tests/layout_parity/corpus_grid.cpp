// SPDX-License-Identifier: MIT
//
// Grid corpus: tracks (fixed, fr, minmax, content, repeat, auto-fill/fit), placement, alignment,
// gaps, nesting (grid in a fixed track, in a content track, in flex, flex in grid) and absolute
// children, all as the engine lays them out today. The nested-grid and absolute cases are the ones
// ADR-143 section 6.3 marks D1 and D2: they pin the CURRENT behavior and are expected to change
// only by an owner-approved delta.

#include "parity_builders.hpp"
#include "parity_corpus.hpp"

#include <string>

namespace tessera::layout_parity {

namespace {

using ui::layout::LayoutInput;

LayoutInput grid(Props extra, std::vector<LayoutInput> children, const char* width = "400px",
                 const char* height = "300px") {
    LayoutInput result =
        box({{"display", "grid"}, {"width", width}, {"height", height}}, std::move(children));
    for (const auto& [property, value] : extra) {
        result.style.set(property, value);
    }
    return result;
}

// A grid that sizes to its content inside a flex column, as the grid unit tests do.
LayoutInput auto_grid(Props extra, std::vector<LayoutInput> children, const char* width = "400px") {
    LayoutInput inner = box({{"display", "grid"}, {"width", width}}, std::move(children));
    for (const auto& [property, value] : extra) {
        inner.style.set(property, value);
    }
    std::vector<LayoutInput> host;
    host.push_back(std::move(inner));
    return box({{"display", "flex"}, {"flex-direction", "column"}, {"align-items", "flex-start"}},
               std::move(host));
}

std::vector<LayoutInput> cells(int count, const char* width = "", const char* height = "") {
    std::vector<LayoutInput> out;
    for (int i = 0; i < count; ++i) {
        LayoutInput cell = box({});
        if (*width != '\0') {
            cell.style.set("width", width);
        }
        if (*height != '\0') {
            cell.style.set("height", height);
        }
        out.push_back(std::move(cell));
    }
    return out;
}

} // namespace

CorpusGroup grid_group() {
    CorpusGroup group{"grid", {}};
    auto& cases = group.cases;

    cases.push_back(
        single("fixed_tracks_auto_placement", 400, 300,
               grid({{"grid-template-columns", "100px 100px"}, {"grid-template-rows", "50px 50px"}},
                    cells(4))));
    cases.push_back(single(
        "fr_tracks", 400, 300,
        grid({{"grid-template-columns", "1fr 3fr"}, {"grid-template-rows", "50px"}}, cells(2))));
    cases.push_back(single("repeat_and_gaps", 400, 300,
                           grid({{"grid-template-columns", "repeat(3, 1fr)"},
                                 {"grid-template-rows", "repeat(2, 60px)"},
                                 {"column-gap", "15px"},
                                 {"row-gap", "9px"}},
                                cells(6))));
    cases.push_back(single("minmax_tracks", 500, 300,
                           grid({{"grid-template-columns", "minmax(100px, 1fr) minmax(200px, 1fr)"},
                                 {"grid-template-rows", "50px"}},
                                cells(2), "500px")));
    cases.push_back(single("minmax_tracks_overflow", 250, 300,
                           grid({{"grid-template-columns", "minmax(100px, 1fr) minmax(200px, 1fr)"},
                                 {"grid-template-rows", "50px"}},
                                cells(2), "250px")));
    cases.push_back(single("auto_fill_columns", 450, 300,
                           grid({{"grid-template-columns", "repeat(auto-fill, 100px)"},
                                 {"grid-auto-rows", "40px"},
                                 {"column-gap", "10px"}},
                                cells(7), "450px")));
    cases.push_back(single("auto_fit_collapses_empty", 450, 300,
                           grid({{"grid-template-columns", "repeat(auto-fit, minmax(100px, 1fr))"},
                                 {"grid-auto-rows", "40px"}},
                                cells(2), "450px")));
    cases.push_back(single("auto_fill_minmax_fr", 450, 300,
                           grid({{"grid-template-columns", "repeat(auto-fill, minmax(100px, 1fr))"},
                                 {"grid-auto-rows", "40px"}},
                                cells(5), "450px")));
    cases.push_back(single("span_and_lines", 330, 300,
                           grid({{"grid-template-columns", "repeat(3, 1fr)"},
                                 {"grid-template-rows", "repeat(2, 50px)"},
                                 {"column-gap", "15px"}},
                                {box({{"grid-column", "1 / span 2"}}),
                                 box({{"grid-column", "3"}, {"grid-row", "span 2"}}),
                                 box({{"grid-column", "1 / 3"}, {"grid-row", "2"}})},
                                "330px")));
    cases.push_back(single("named_lines_and_negative", 400, 300,
                           grid({{"grid-template-columns", "[a] 100px [b] 100px [c]"},
                                 {"grid-template-rows", "[top] 50px [mid] 50px [bottom]"}},
                                {box({{"grid-column", "-2 / -1"}}), box({{"grid-column", "1"}})})));
    cases.push_back(
        single("template_areas", 400, 300,
               grid({{"grid-template-columns", "100px 1fr"},
                     {"grid-template-rows", "40px 1fr 30px"},
                     {"grid-template-areas", "\"head head\" \"nav main\" \"foot foot\""}},
                    {box({{"grid-area", "main"}}), box({{"grid-area", "head"}}),
                     box({{"grid-area", "nav"}}), box({{"grid-area", "foot"}})})));
    cases.push_back(single(
        "auto_flow_column_dense", 400, 300,
        grid({{"grid-template-rows", "50px 50px"},
              {"grid-auto-columns", "60px"},
              {"grid-auto-flow", "column dense"}},
             {box({{"grid-row", "span 2"}}), box({}), box({}), box({{"grid-column", "1"}})})));
    cases.push_back(single("implicit_rows_and_columns", 400, 300,
                           grid({{"grid-template-columns", "100px"},
                                 {"grid-template-rows", "40px"},
                                 {"grid-auto-rows", "30px 50px"},
                                 {"grid-auto-columns", "50px 100px"}},
                                {box({}), box({{"grid-column", "3"}}), box({}), box({})})));
    cases.push_back(single("alignment_items_and_self", 400, 300,
                           grid({{"grid-template-columns", "200px"},
                                 {"grid-template-rows", "100px"},
                                 {"justify-items", "center"},
                                 {"align-items", "center"}},
                                {sized("50px", "20px"), box({{"width", "50px"},
                                                             {"height", "20px"},
                                                             {"justify-self", "end"},
                                                             {"align-self", "start"}})})));
    cases.push_back(single("justify_content_align_content", 400, 300,
                           grid({{"grid-template-columns", "100px 100px"},
                                 {"grid-template-rows", "50px 50px"},
                                 {"justify-content", "space-between"},
                                 {"align-content", "center"}},
                                cells(4))));
    cases.push_back(single("track_percent_and_fit_content", 400, 300,
                           grid({{"grid-template-columns", "25% fit-content(100px) 1fr"},
                                 {"grid-template-rows", "50px"}},
                                {box({}), sized("150px", "20px"), box({})})));

    // Content-sized tracks: items decide, text measured by the stub and the face.
    cases.push_back(
        single("content_tracks_auto", 400, 300,
               auto_grid({{"grid-template-columns", "auto auto 1fr"}, {"column-gap", "5px"}},
                         {sized("60px", "20px"), sized("90px", "35px"), box({{"height", "10px"}}),
                          sized("40px", "15px"), sized("20px", "10px"), box({})})));
    cases.push_back(
        single("content_tracks_min_max_content", 400, 300,
               auto_grid({{"grid-template-columns", "min-content max-content 1fr"}},
                         {text({}, "alpha beta gamma"), text({}, "delta epsilon"), box({})}),
               Measurer::Stub));
    cases.push_back(
        single("content_tracks_text_font", 400, 300,
               auto_grid({{"grid-template-columns", "auto auto 1fr"}},
                         {text({}, "Name"), text({}, "A somewhat longer cell"), text({}, "end"),
                          text({}, "row two"), text({}, "b"), text({}, "c")}),
               Measurer::Font));
    cases.push_back(single("content_row_tracks", 400, 300,
                           auto_grid({{"grid-template-columns", "100px 100px"},
                                      {"grid-template-rows", "auto min-content"}},
                                     {sized("50px", "30px"), sized("50px", "45px"),
                                      sized("50px", "12px"), sized("50px", "8px")},
                                     "200px")));
    cases.push_back(single(
        "span_over_content_tracks", 400, 300,
        auto_grid({{"grid-template-columns", "auto auto"}},
                  {box({{"grid-column", "1 / span 2"}, {"width", "200px"}, {"height", "10px"}}),
                   sized("40px", "10px"), sized("60px", "10px")})));
    cases.push_back(
        single("text_items_wrap_in_track", 400, 300,
               auto_grid({{"grid-template-columns", "120px 1fr"}},
                         {text({}, "wraps inside a fixed one hundred twenty track", true),
                          text({}, "and this one takes the remaining free width", true)}),
               Measurer::Font));

    // Nesting (D1) and absolute children (D2), as today.
    cases.push_back(single(
        "nested_grid_fixed_track", 400, 300,
        grid({{"grid-template-columns", "200px 1fr"}, {"grid-template-rows", "100px"}},
             {grid({{"grid-template-columns", "1fr 1fr"}, {"grid-template-rows", "50px 50px"}},
                   cells(4), "100%", "100%"),
              box({})})));
    cases.push_back(
        single("nested_grid_content_track_D1", 400, 300,
               auto_grid({{"grid-template-columns", "auto auto"}},
                         {box({{"display", "grid"}, {"grid-template-columns", "40px 40px"}},
                              cells(2, "", "20px")),
                          sized("30px", "20px")})));
    cases.push_back(single(
        "nested_grid_explicit_size", 400, 300,
        auto_grid(
            {{"grid-template-columns", "auto auto"}},
            {box({{"display", "grid"}, {"width", "100px"}, {"grid-template-columns", "50px 50px"}},
                 cells(2, "", "20px")),
             sized("30px", "20px")})));
    cases.push_back(single(
        "grid_in_flex_row", 400, 300,
        box({{"display", "flex"}, {"width", "400px"}, {"height", "100px"}},
            {box({{"display", "grid"}, {"flex-grow", "1"}, {"grid-template-columns", "1fr 1fr"}},
                 cells(2, "", "30px")),
             sized("50px", "50px")})));
    cases.push_back(
        single("flex_inside_grid_item", 400, 300,
               grid({{"grid-template-columns", "200px 1fr"}, {"grid-template-rows", "80px"}},
                    {box({{"display", "flex"}, {"align-items", "flex-end"}},
                         {sized("40px", "20px"), box({{"flex-grow", "1"}, {"height", "50px"}})}),
                     box({{"display", "flex"}, {"flex-direction", "column"}},
                         {box({{"flex-grow", "1"}}), sized("10px", "10px")})})));
    cases.push_back(single("absolute_child_D2", 400, 300,
                           grid({{"grid-template-columns", "100px 100px"},
                                 {"grid-template-rows", "50px 50px"},
                                 {"position", "relative"}},
                                {box({}), box({}),
                                 box({{"position", "absolute"},
                                      {"left", "5px"},
                                      {"top", "7px"},
                                      {"width", "30px"},
                                      {"height", "30px"}}),
                                 box({})})));
    cases.push_back(single("padding_border_gap", 400, 300,
                           grid({{"grid-template-columns", "1fr 2fr"},
                                 {"grid-template-rows", "40px 40px"},
                                 {"padding-left", "12px"},
                                 {"padding-top", "6px"},
                                 {"border-left-width", "3px"},
                                 {"border-left-style", "solid"},
                                 {"gap", "8px"},
                                 {"box-sizing", "border-box"}},
                                cells(4))));
    cases.push_back(
        single("item_margins_and_stretch", 400, 300,
               grid({{"grid-template-columns", "150px 150px"}, {"grid-template-rows", "60px"}},
                    {box({{"margin-left", "10px"}, {"margin-top", "5px"}}),
                     box({{"width", "50px"}, {"margin-left", "auto"}})})));
    return group;
}

} // namespace tessera::layout_parity
