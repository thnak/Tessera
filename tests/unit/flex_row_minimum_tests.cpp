// SPDX-License-Identifier: MIT
//
// The automatic minimum width of a flex item in a row (CSS Flexbox 1 section 4.5): an item with
// `min-width` unset and `overflow: visible` does not shrink below its longest word, so a squeezed
// button label never breaks inside a word. The rules were measured in Chromium (issue #1910); the
// widths come from the stub measurer, so they are read back instead of written out.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"

#include <cmath>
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

int failures = 0;

using Values = std::initializer_list<std::pair<const char*, const char*>>;

// "Xóa hết" (the reported label) and a longer neighbour.
const std::string kShort = "X\xC3\xB3\x61 h\xE1\xBA\xBFt";
const std::string kLong =
    "Gi\xE1\xBB\xAF l\xE1\xBA\xA1i cu\xE1\xBB\x99\x63 tr\xC3\xB2 chuy\xE1\xBB\x87n";

ComputedStyle style(Values values, Values extra = {}) {
    ComputedStyle result;
    result.set("display", "flex");
    result.set("flex-shrink", "1");
    for (const auto& [property, value] : values) {
        result.set(property, value);
    }
    for (const auto& [property, value] : extra) {
        result.set(property, value);
    }
    return result;
}

LayoutInput text(std::uint64_t id, const std::string& value, Values extra = {}) {
    return LayoutInput{id, style({}, extra), {}, value};
}

// A button-like item: a padded flex box around a text leaf.
LayoutInput item(std::uint64_t id, const std::string& label, Values extra = {}) {
    return LayoutInput{id,
                       style({{"padding-left", "4px"}, {"padding-right", "4px"}}, extra),
                       {text(id + 1, label, extra)},
                       {}};
}

LayoutInput row(const char* width, std::vector<LayoutInput> children, Values extra = {}) {
    return LayoutInput{1,
                       style({{"width", width}, {"align-items", "flex-start"}}, extra),
                       std::move(children),
                       {}};
}

LayoutResult layout(LayoutInput input) {
    const LayoutEngine engine;
    return engine.layout(input, LayoutViewport{1000.0f, 600.0f});
}

float width_of(const LayoutResult& result, std::uint64_t id) {
    for (const LayoutBox& found : result.boxes) {
        if (found.id == id) {
            return found.bounds.width;
        }
    }
    return -1.0f;
}

float height_of(const LayoutResult& result, std::uint64_t id) {
    for (const LayoutBox& found : result.boxes) {
        if (found.id == id) {
            return found.bounds.height;
        }
    }
    return -1.0f;
}

void expect_near(float got, float want, const char* message) {
    if (std::abs(got - want) > 0.05f) {
        tessera::testing::err() << "FAIL: " << message << ": got " << got << " want " << want
                                << "\n";
        ++failures;
    }
}

void expect(bool ok, const char* message) {
    if (!ok) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

// The width of `value` on one line.
float line_width(const std::string& value) {
    return width_of(layout(row("900px", {text(2, value)})), 2);
}

} // namespace

int main() {
    const float word = line_width("h\xE1\xBA\xBFt");
    const float line = line_width(kShort);
    const float one_line = height_of(layout(row("900px", {text(2, kShort)})), 2);
    const float floor = word + 8.0f;
    expect(word > 0.0f && line > word, "the measurer reports the words");

    for (const char* wrap : {"normal", "break-word"}) {
        const LayoutResult result =
            layout(row("40px", {item(2, kShort, {{"overflow-wrap", wrap}}), item(4, kLong)}));
        expect_near(width_of(result, 2), floor, "a squeezed item keeps its longest word");
        expect_near(height_of(result, 3), 2.0f * one_line, "the label wraps at the space only");
        expect(width_of(result, 4) > 40.0f, "the items overflow the row, as in a browser");
    }
    for (const auto& [property, value] :
         {std::pair{"overflow-wrap", "anywhere"}, std::pair{"word-break", "break-all"},
          std::pair{"word-break", "break-word"}}) {
        const LayoutResult result =
            layout(row("20px", {item(2, kShort, {{property, value}}), item(4, "ab")}));
        expect(width_of(result, 2) < floor, "an author who allows breaking gets it");
    }
    {
        const LayoutResult result =
            layout(row("30px", {item(2, kShort, {{"min-width", "0px"}}), item(4, kShort)}));
        expect(width_of(result, 2) < floor, "min-width: 0 opts out");
        const LayoutResult clipped = layout(
            row("30px", {item(2, kShort, {{"overflow-x", "hidden"}, {"overflow-y", "hidden"}}),
                         item(4, kShort)}));
        expect(width_of(clipped, 2) < floor, "a clipping item opts out");
    }
    {
        const LayoutResult result =
            layout(row("30px", {item(2, kShort, {{"width", "12px"}}), item(4, kShort)}));
        expect_near(width_of(result, 2), 20.0f, "a declared width caps the minimum");
    }
    {
        const LayoutResult result =
            layout(row("400px", {item(2, kShort, {{"flex-basis", "1px"}}), item(4, "ab")}));
        expect_near(width_of(result, 2), floor, "a small flex-basis is raised to the minimum");
    }
    {
        const Values flex = {{"flex-grow", "1"}, {"flex-basis", "0px"}};
        const LayoutResult even =
            layout(row("400px", {item(2, "ab", flex), item(4, kShort, flex)}));
        expect_near(width_of(even, 2), 200.0f, "equal columns stay equal when the words fit");
        expect_near(width_of(even, 4), 200.0f, "equal columns stay equal when the words fit");
        const std::string token(30, 'm');
        const float long_floor = line_width(token) + 8.0f;
        const std::string total = std::to_string(static_cast<int>(long_floor) + 60) + "px";
        const LayoutResult uneven =
            layout(row(total.c_str(), {item(2, "ab", flex), item(4, token, flex)}));
        expect_near(width_of(uneven, 4), long_floor, "the long word freezes its column");
        expect_near(width_of(uneven, 2),
                    static_cast<float>(static_cast<int>(long_floor) + 60) - long_floor,
                    "the other column takes the rest");
    }
    {
        const Values flex = {{"flex-grow", "1"}, {"flex-basis", "0px"}};
        const LayoutResult wrapped = layout(
            row("40px", {item(2, kShort, flex), item(4, kShort, flex)}, {{"flex-wrap", "wrap"}}));
        expect_near(width_of(wrapped, 2), 40.0f, "items whose minimums do not fit wrap");
        expect_near(width_of(wrapped, 4), 40.0f, "items whose minimums do not fit wrap");
    }
    {
        // A retained engine re-distributes when a dirty item's word outgrows its share.
        const Values flex = {{"flex-grow", "1"}, {"flex-basis", "0px"}};
        const auto tree = [&](const std::string& label) {
            return row("200px", {item(2, "ab", flex), item(4, label, flex)}, {{"height", "80px"}});
        };
        const LayoutEngine engine;
        const LayoutViewport viewport{1000.0f, 600.0f};
        (void)engine.layout(tree("ab"), viewport);
        const std::string token(30, 'm');
        const LayoutResult updated = engine.layout(tree(token), viewport);
        expect_near(width_of(updated, 4), width_of(layout(tree(token)), 4),
                    "an update matches a fresh layout");
        const LayoutResult restored = engine.layout(tree("ab"), viewport);
        expect_near(width_of(restored, 4), 100.0f, "and shares the row evenly again");
    }
    return failures == 0 ? 0 : 1;
}
