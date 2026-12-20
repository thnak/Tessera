// SPDX-License-Identifier: MIT
//
// Block and text corpus: block fill (the block-fill rules of layout_block_fill.cpp, no margin
// collapsing), and text leaves measured by the stub and by the real face. Text cases are built
// once and added for both measurers so the two outputs sit side by side in the snapshot.

#include "parity_builders.hpp"
#include "parity_corpus.hpp"

#include <functional>
#include <string>
#include <utility>

namespace tessera::layout_parity {

namespace {

using ui::layout::LayoutInput;
using TextBuilder = std::function<LayoutInput()>;

void add_both(std::vector<CorpusCase>& cases, const std::string& name, float width, float height,
              const TextBuilder& build) {
    cases.push_back(single(name + "_stub", width, height, build(), Measurer::Stub));
    cases.push_back(single(name + "_font", width, height, build(), Measurer::Font));
}

constexpr const char* kParagraph =
    "The quick brown fox jumps over the lazy dog while seven wizards quickly box jars";

LayoutInput contents(std::vector<LayoutInput> children) {
    return box({{"display", "contents"}}, std::move(children));
}

} // namespace

CorpusGroup block_text_group() {
    CorpusGroup group{"block_text", {}};
    auto& cases = group.cases;

    // Block fill.
    cases.push_back(
        single("block_children_fill_width", 400, 300,
               box({{"display", "block"}}, {box({{"height", "30px"}}), box({{"height", "40px"}}),
                                            box({{"height", "20px"}, {"width", "100px"}})})));
    cases.push_back(single(
        "block_padding_and_nested", 400, 300,
        box({{"display", "block"},
             {"padding-left", "20px"},
             {"padding-right", "10px"},
             {"padding-top", "5px"}},
            {box({{"display", "block"}, {"padding-left", "7px"}}, {box({{"height", "25px"}})}),
             box({{"height", "15px"}})})));
    cases.push_back(
        single("block_margins_do_not_collapse", 400, 300,
               box({{"display", "block"}}, {box({{"height", "20px"}, {"margin-bottom", "16px"}}),
                                            box({{"height", "20px"}, {"margin-top", "16px"}})})));
    cases.push_back(single("block_max_width_auto_margins", 900, 300,
                           box({{"display", "block"}}, {box({{"display", "block"},
                                                             {"max-width", "500px"},
                                                             {"margin-left", "auto"},
                                                             {"margin-right", "auto"},
                                                             {"height", "10px"}})})));
    cases.push_back(
        single("block_min_width_wins", 300, 300,
               box({{"display", "block"}}, {box({{"min-width", "350px"}, {"height", "10px"}}),
                                            box({{"width", "50%"}, {"height", "10px"}})})));
    cases.push_back(
        single("block_root_grows_with_content", 400, 100,
               box({{"display", "block"}, {"padding-top", "10px"}}, {box({{"height", "300px"}})})));
    cases.push_back(single(
        "block_in_flex_row", 400, 100,
        box({{"display", "flex"}, {"width", "400px"}, {"height", "100px"}},
            {box({{"display", "block"}, {"width", "150px"}},
                 {box({{"height", "10px"}}), box({{"height", "20px"}})}),
             box({{"display", "block"}, {"flex-grow", "1"}}, {box({{"height", "35px"}})})})));
    cases.push_back(single(
        "block_with_flex_child", 400, 300,
        box({{"display", "block"}}, {box({{"display", "flex"}, {"height", "40px"}},
                                         {box({{"flex-grow", "1"}}), box({{"width", "60px"}})}),
                                     box({{"height", "10px"}})})));
    cases.push_back(single("block_inline_text_children", 400, 300,
                           box({{"display", "block"}},
                               {text({}, "first line"), text({{"font-size", "24px"}}, "second"),
                                box({{"height", "8px"}})}),
                           Measurer::Stub));

    // `display: contents` hosts in a block parent (ADR-136, slice 4): the host has no box, and its
    // children join the block stack in place, nested hosts included.
    cases.push_back(single(
        "block_contents_flattens", 400, 300,
        box({{"display", "block"}},
            {contents({box({{"height", "20px"}}), box({{"height", "30px"}, {"width", "50px"}})}),
             box({{"height", "10px"}})})));
    cases.push_back(
        single("block_nested_contents_and_flex", 400, 300,
               box({{"display", "block"}},
                   {contents({contents({box({{"height", "15px"}})}), box({{"height", "25px"}})}),
                    box({{"display", "flex"}, {"height", "40px"}}, {box({{"flex-grow", "1"}})}),
                    box({{"height", "10px"}})})));

    // Text leaves.
    add_both(cases, "text_single_line", 400, 100, [] {
        return box({{"display", "flex"}, {"align-items", "flex-start"}},
                   {text({}, "Hello, layout")});
    });
    add_both(cases, "text_font_sizes", 400, 200, [] {
        return box(
            {{"display", "flex"}, {"flex-direction", "column"}, {"align-items", "flex-start"}},
            {text({{"font-size", "10px"}}, "ten"), text({{"font-size", "18px"}}, "eighteen"),
             text({{"font-size", "40px"}}, "forty")});
    });
    add_both(cases, "text_wraps_in_fixed_width", 400, 300, [] {
        return box({{"display", "flex"}, {"flex-direction", "column"}, {"width", "160px"}},
                   {text({}, kParagraph, true)});
    });
    add_both(cases, "text_max_width_wraps", 400, 300, [] {
        return box(
            {{"display", "flex"}, {"flex-direction", "column"}, {"align-items", "flex-start"}},
            {text({{"max-width", "120px"}}, kParagraph, true)});
    });
    add_both(cases, "text_nowrap_overflows", 400, 100, [] {
        return box({{"display", "flex"},
                    {"flex-direction", "column"},
                    {"width", "100px"},
                    {"align-items", "flex-start"}},
                   {text({{"white-space", "nowrap"}}, kParagraph)});
    });
    add_both(cases, "text_line_height", 400, 300, [] {
        return box({{"display", "flex"}, {"flex-direction", "column"}, {"width", "140px"}},
                   {text({{"line-height", "30px"}}, "tall lines wrap here", true),
                    text({{"line-height", "1"}, {"font-size", "20px"}}, "unit lines", true)});
    });
    // The shrinking paragraph is 15 px so its shrunk width (about 112 px) is not a whole number of
    // stub advances: at 16 px it was exactly 14 characters, and whether that line fitted differed
    // between MSVC and Linux (the shrink arithmetic ends a float ulp apart).
    add_both(cases, "text_in_flex_row_grow", 400, 100, [] {
        return box({{"display", "flex"}, {"width", "400px"}, {"align-items", "flex-start"}},
                   {text({{"flex-grow", "1"}}, "grows to the free space"),
                    text({}, "fixed content"),
                    text({{"flex-shrink", "1"}, {"font-size", "15px"}}, kParagraph, true)});
    });
    add_both(cases, "text_padding_border_fit", 400, 200, [] {
        return box(
            {{"display", "flex"}, {"flex-direction", "column"}, {"align-items", "flex-start"}},
            {text({{"padding-left", "8px"},
                   {"padding-top", "4px"},
                   {"border-left-width", "2px"},
                   {"border-left-style", "solid"},
                   {"width", "90px"},
                   {"height", "60px"}},
                  "padded text", true),
             text({{"width", "30px"}, {"height", "10px"}}, "overflowing text here", true)});
    });
    add_both(cases, "text_letter_and_word_spacing", 400, 100, [] {
        return box({{"display", "flex"}, {"align-items", "flex-start"}},
                   {text({{"letter-spacing", "2px"}}, "spaced letters"),
                    text({{"word-spacing", "6px"}}, "spaced word gaps")});
    });
    add_both(cases, "text_transform_and_pre", 400, 200, [] {
        return box(
            {{"display", "flex"}, {"flex-direction", "column"}, {"align-items", "flex-start"}},
            {text({{"text-transform", "uppercase"}}, "make me loud"),
             text({{"white-space", "pre"}}, "line one\nline two longer")});
    });
    add_both(cases, "text_unicode_and_empty", 400, 200, [] {
        return box(
            {{"display", "flex"}, {"flex-direction", "column"}, {"align-items", "flex-start"}},
            {text({}, "caf\xC3\xA9 na\xC3\xAFve \xE2\x80\x94 \xE6\xBC\xA2\xE5\xAD\x97"),
             text({}, ""), text({}, " ")});
    });
    add_both(cases, "text_stretch_column", 400, 200, [] {
        return box({{"display", "flex"}, {"flex-direction", "column"}, {"width", "200px"}},
                   {text({}, "stretched across the column width", true),
                    text({{"align-self", "center"}}, "centered")});
    });
    add_both(cases, "text_min_content_in_wrap_row", 200, 200, [] {
        return box(
            {{"display", "flex"},
             {"flex-wrap", "wrap"},
             {"width", "200px"},
             {"align-items", "flex-start"}},
            {text({}, "alpha beta"), text({}, "gamma"), text({}, "a considerably longer item")});
    });
    return group;
}

} // namespace tessera::layout_parity
