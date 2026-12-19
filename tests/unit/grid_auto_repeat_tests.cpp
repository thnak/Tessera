// SPDX-License-Identifier: MIT
//
// `repeat(auto-fill | auto-fit, <track-list>)` of issue #1305: the grammar and its rejects, the
// repetition count from the container size (gaps, fixed tracks, a minimum of one), auto-fit
// collapsing empty repetitions so the used ones stretch, line names around the repeat, and the same
// on rows. Every expected box is derived from CSS Grid Layout 2 section 7.2.3.2 by hand.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/style/layout/grid_values.hpp"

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
namespace style_ns = tessera::ui::style;

int failures = 0;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "grid_auto_repeat: " << message << "\n";
        ++failures;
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

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) <= 0.01f;
}

const LayoutBox* find(const LayoutResult& result, std::uint64_t id) {
    for (const LayoutBox& box : result.boxes) {
        if (box.id == id) {
            return &box;
        }
    }
    return nullptr;
}

bool box_is(const LayoutResult& result, std::uint64_t id, float x, float y, float width,
            float height, const std::string& what) {
    const LayoutBox* box = find(result, id);
    if (box == nullptr) {
        return expect(false, what + ": box missing");
    }
    const bool ok = near(box->bounds.x, x) && near(box->bounds.y, y) &&
                    near(box->bounds.width, width) && near(box->bounds.height, height);
    if (!ok) {
        tessera::testing::err() << "  " << what << ": expected " << x << "," << y << " " << width
                                << "x" << height << " got " << box->bounds.x << "," << box->bounds.y
                                << " " << box->bounds.width << "x" << box->bounds.height << "\n";
    }
    return expect(ok, what);
}

std::vector<LayoutInput> items(std::uint64_t first, int count) {
    std::vector<LayoutInput> out;
    for (int i = 0; i < count; ++i) {
        out.push_back(node(first + static_cast<std::uint64_t>(i), {}));
    }
    return out;
}

void grammar() {
    using style_ns::parse_grid_template;
    const auto ok = [](const char* text) { return parse_grid_template(text).valid; };
    expect(ok("repeat(auto-fill, 100px)"), "auto-fill of a fixed track");
    expect(ok("repeat(auto-fit, minmax(100px, 1fr))"), "auto-fit of minmax(fixed, fr)");
    expect(ok("repeat(AUTO-FILL, minmax(10%, 20%))"), "any case, percentages");
    expect(ok("repeat(auto-fill, 50px 100px) 20px"), "a multi-track pattern and a track after");
    expect(ok("[a] repeat(auto-fill, 100px) [b]"), "names around the repeat");
    expect(!ok("repeat(auto-fill, minmax(auto, 1fr))"), "no definite size: invalid");
    expect(!ok("repeat(auto-fill, 1fr)"), "an fr pattern track: invalid");
    expect(!ok("repeat(auto-fill, auto)"), "an auto pattern track: invalid");
    expect(!ok("repeat(auto-fill, [x] 100px)"), "names inside an auto-repeat: invalid");
    expect(!ok("repeat(auto-fill, 100px) repeat(auto-fit, 50px)"), "two auto-repeats: invalid");
    expect(!ok("repeat(auto-fill)") && !ok("repeat(auto-fill, )"), "an empty pattern: invalid");
    expect(!ok("repeat(auto, 100px)"), "the keyword must be auto-fill or auto-fit");
    expect(style_ns::is_supported_grid_value("grid-template-columns",
                                             "repeat(auto-fill, minmax(120px, 1fr))"),
           "@supports sees auto-fill as valid");

    const style_ns::GridTemplate parsed =
        parse_grid_template("10px [a] repeat(auto-fit, 20px 30px) [b] 40px");
    expect(parsed.auto_repeat.present && parsed.auto_repeat.fit && parsed.auto_repeat.index == 1 &&
               parsed.auto_repeat.pattern.size() == 2 && parsed.tracks.size() == 2,
           "the repeat is recorded at its place, outside the track list");
    const style_ns::GridTemplate three = style_ns::expand_auto_repeat(parsed, 3);
    expect(three.tracks.size() == 8 && !three.auto_repeat.present && three.line_names.size() == 9,
           "3 repetitions of a 2-track pattern: 2 + 6 tracks and 9 lines");
    expect(three.line_names[1].size() == 1 && three.line_names[1][0] == "a" &&
               three.line_names[7].size() == 1 && three.line_names[7][0] == "b",
           "start names on the first repeated line, end names on the line after the last");
    expect(style_ns::expand_auto_repeat(parsed, 100000).tracks.size() <= 1000,
           "the expansion is capped at the track limit");
}

void layout() {
    const LayoutEngine engine;
    {
        // 350 px / 100 px = 3 columns; 7 items wrap into 3 rows of 20 px.
        const LayoutInput grid = node(1,
                                      style({{"display", "grid"},
                                             {"width", "350px"},
                                             {"height", "300px"},
                                             {"grid-template-columns", "repeat(auto-fill, 100px)"},
                                             {"grid-auto-rows", "20px"}}),
                                      items(2, 7));
        const LayoutResult result = engine.layout(grid, LayoutViewport{350.0f, 300.0f});
        box_is(result, 4, 200, 0, 100, 20, "third column");
        box_is(result, 5, 0, 20, 100, 20, "the fourth item wraps to the second row");
        box_is(result, 8, 0, 40, 100, 20, "the seventh item is in the third row");
    }
    {
        // 350 px with 10 px gaps: (350 + 10) / (100 + 10) = 3.27 -> 3; 4 would need 430.
        const LayoutInput grid = node(10,
                                      style({{"display", "grid"},
                                             {"width", "350px"},
                                             {"height", "100px"},
                                             {"column-gap", "10px"},
                                             {"grid-template-columns", "repeat(auto-fill, 100px)"},
                                             {"grid-auto-rows", "20px"}}),
                                      items(11, 4));
        const LayoutResult result = engine.layout(grid, LayoutViewport{350.0f, 100.0f});
        box_is(result, 13, 220, 0, 100, 20, "three columns with gaps (100 + 10 + 100 + 10)");
        box_is(result, 14, 0, 20, 100, 20, "the fourth item wraps");
        const LayoutInput exact = node(20,
                                       style({{"display", "grid"},
                                              {"width", "320px"},
                                              {"height", "100px"},
                                              {"column-gap", "10px"},
                                              {"grid-template-columns", "repeat(auto-fill, 100px)"},
                                              {"grid-auto-rows", "20px"}}),
                                       items(21, 4));
        box_is(engine.layout(exact, LayoutViewport{320.0f, 100.0f}), 24, 0, 20, 100, 20,
               "an exact fit (3 x 100 + 2 x 10 = 320) keeps 3 columns and wraps the fourth item");
    }
    {
        // A fixed track before the repeat: (360 - 50) / 100 = 3 repetitions.
        const LayoutInput grid =
            node(30,
                 style({{"display", "grid"},
                        {"width", "360px"},
                        {"height", "100px"},
                        {"grid-template-columns", "50px repeat(auto-fill, 100px)"},
                        {"grid-auto-rows", "20px"}}),
                 items(31, 5));
        const LayoutResult result = engine.layout(grid, LayoutViewport{360.0f, 100.0f});
        box_is(result, 31, 0, 0, 50, 20, "the fixed track");
        box_is(result, 34, 250, 0, 100, 20, "the third repetition");
        box_is(result, 35, 0, 20, 50, 20, "wraps after four columns");
    }
    {
        // Never fewer than one repetition, even when it overflows.
        const LayoutInput grid = node(40,
                                      style({{"display", "grid"},
                                             {"width", "50px"},
                                             {"height", "100px"},
                                             {"grid-template-columns", "repeat(auto-fill, 100px)"},
                                             {"grid-auto-rows", "20px"}}),
                                      items(41, 2));
        box_is(engine.layout(grid, LayoutViewport{50.0f, 100.0f}), 42, 0, 20, 100, 20,
               "a container narrower than one track still gets one column");
    }
    {
        // auto-fit: three 100px-minimum columns fit in 350 px, only two items: the empty third
        // collapses and the two stretch (1fr) to 175 px; auto-fill keeps it, so they get 116.67.
        const LayoutInput fit =
            node(50,
                 style({{"display", "grid"},
                        {"width", "350px"},
                        {"height", "40px"},
                        {"grid-template-columns", "repeat(auto-fit, minmax(100px, 1fr))"},
                        {"grid-auto-rows", "20px"}}),
                 items(51, 2));
        const LayoutResult fit_result = engine.layout(fit, LayoutViewport{350.0f, 40.0f});
        box_is(fit_result, 51, 0, 0, 175, 20, "auto-fit: the first item stretches");
        box_is(fit_result, 52, 175, 0, 175, 20, "auto-fit: the second item stretches");
        const LayoutInput fill =
            node(60,
                 style({{"display", "grid"},
                        {"width", "350px"},
                        {"height", "40px"},
                        {"grid-template-columns", "repeat(auto-fill, minmax(100px, 1fr))"},
                        {"grid-auto-rows", "20px"}}),
                 items(61, 2));
        const LayoutResult fill_result = engine.layout(fill, LayoutViewport{350.0f, 40.0f});
        box_is(fill_result, 61, 0, 0, 350.0f / 3.0f, 20,
               "auto-fill: the empty track keeps its share");
        box_is(fill_result, 62, 350.0f / 3.0f, 0, 350.0f / 3.0f, 20, "auto-fill: the second item");
    }
    {
        // auto-fit with a full row and a partial one: the used tracks stay, nothing collapses.
        const LayoutInput fit =
            node(70,
                 style({{"display", "grid"},
                        {"width", "300px"},
                        {"height", "60px"},
                        {"grid-template-columns", "repeat(auto-fit, minmax(100px, 1fr))"},
                        {"grid-auto-rows", "20px"}}),
                 items(71, 4));
        const LayoutResult result = engine.layout(fit, LayoutViewport{300.0f, 60.0f});
        box_is(result, 73, 200, 0, 100, 20, "auto-fit with every column used");
        box_is(result, 74, 0, 20, 100, 20, "the fourth item wraps");
    }
    {
        // Line names around the repeat: `full` spans every repeated column.
        const LayoutInput named = node(
            80,
            style({{"display", "grid"},
                   {"width", "300px"},
                   {"height", "60px"},
                   {"grid-template-columns", "[full-start] repeat(auto-fill, 100px) [full-end]"},
                   {"grid-auto-rows", "20px"}}),
            {node(81, style({{"grid-column", "full-start / full-end"}})),
             node(82, style({{"grid-column", "full-start / span 2"}}))});
        const LayoutResult result = engine.layout(named, LayoutViewport{300.0f, 60.0f});
        box_is(result, 81, 0, 0, 300, 20, "full-start / full-end covers the three columns");
        box_is(result, 82, 0, 20, 200, 20, "full-start / span 2");
    }
    {
        // Rows: a definite height of 100 holds three 30 px rows.
        const LayoutInput rows = node(90,
                                      style({{"display", "grid"},
                                             {"width", "40px"},
                                             {"height", "100px"},
                                             {"grid-template-rows", "repeat(auto-fill, 30px)"},
                                             {"grid-template-columns", "40px"},
                                             {"grid-auto-rows", "30px"}}),
                                      items(91, 4));
        const LayoutResult result = engine.layout(rows, LayoutViewport{40.0f, 100.0f});
        box_is(result, 93, 0, 60, 40, 30, "the third explicit row");
        box_is(result, 94, 0, 90, 40, 30, "the fourth item is an implicit row (30 px)");
    }
}

} // namespace

int main() {
    grammar();
    layout();
    if (failures == 0) {
        tessera::testing::out() << "grid_auto_repeat: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
