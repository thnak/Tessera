// SPDX-License-Identifier: MIT
//
// Issue #1252 item 3: a long `Text` in a column Stack/card did not wrap at the container width; it
// ran out of the card. Layout measured the wrap, but the box was then shrunk by its parent (a
// column with a height budget and a shrinkable child), and paint used "is the box taller than one
// line?" as a proxy for "did layout wrap?" - so it painted the whole paragraph as one overflowing
// run.
//
// The regression guard runs the REAL layout engine, applies its boxes to the scene, then paints,
// and pins three things:
//   * the painted breaks are layout's: the painted line count equals the measured line count at the
//     text's content width, and no painted run leaves the content box horizontally;
//   * a long unbreakable word is broken at the same points layout broke it (the earlier reverted
//     attempt clipped words mid-glyph);
//   * a label that fits one line still paints as the single whole-text run (the fast path every
//     one-line Text keeps, so existing goldens do not move).
//
// Deterministic: the stub measurer and `StubPaintTextMetrics`, no wall clock, no fonts.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/apply_layout.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/text/font_metrics.hpp"
#include "tessera/ui/text/text_layout.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::PaintData;
using tessera::ui::layout::LayoutEngine;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;
using tessera::ui::paint::paint_scene;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::RoundedClip;
using tessera::ui::paint::StyleProvider;
using tessera::ui::paint::TextDraw;
using tessera::ui::style::ComputedStyle;
using tessera::ui::text::StubFontMetricsProvider;
using tessera::ui::text::TextConstraints;
using tessera::ui::text::TextLayout;

constexpr float kFontSize = 16.0f;
constexpr float kLineHeight = 19.2f; // the 16 px fixture's line box
constexpr std::string_view kParagraph =
    "one two three four five six seven eight nine ten eleven twelve thirteen fourteen";
constexpr std::string_view kLongWord = "Supercalifragilisticexpialidocious";
constexpr std::string_view kLabel = "Primary";

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "layout_paint_text_wrap: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) <= 0.01f;
}

ComputedStyle styled(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle style;
    for (const auto& [property, value] : values) {
        style.set(property, value);
    }
    return style;
}

class StubStyles final : public StyleProvider {
public:
    void set(NodeId id, ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? ComputedStyle{} : found->second;
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
};

class RecordingSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const Color&) override {}
    void fill_rounded_rect(const Rect&, const Color&, float) override {}
    void push_clip(const RoundedClip&) override {}
    void pop_clip() override {}
    void draw_text(const TextDraw& run) override {
        texts.push_back(Run{run.rect, std::string(run.text)});
    }
    struct Run {
        Rect rect;
        std::string text;
    };
    std::vector<Run> texts;
};

// One scene: a container with a `Text` leaf (id 2). The container styles are the Stack/card shapes
// this issue names; the text uses the fixture's 16 px line box.
struct Case {
    const char* name;
    ComputedStyle container;
    std::string text;
    // Optional fixed-height View placed before the text, so a column with a height budget has to
    // shrink the text box (the reported shape: a heading row above the body).
    bool sibling = false;
    // The text opts into shrinking (`min-height: 0`), as a body label in a bounded column does.
    bool shrinkable_text = false;
};

struct Painted {
    float box_width = 0.0f;
    float box_height = 0.0f;
    float box_left = 0.0f;
    std::size_t measured_lines = 0;
    std::vector<RecordingSink::Run> runs;
};

Painted paint_case(const Case& test) {
    const ComputedStyle text_style =
        test.shrinkable_text
            ? styled({{"font-size", "16px"}, {"min-height", "0px"}, {"flex-shrink", "1"}})
            : styled({{"font-size", "16px"}});

    // Forward paint's wrap opt-in to layout the way the host does, so layout's text-fit fact uses
    // the same wrap decision paint will.
    LayoutInput root;
    root.id = 1;
    root.style = test.container;
    LayoutInput sibling;
    sibling.id = 3;
    sibling.style = styled({{"height", "20px"}, {"flex-shrink", "0"}});
    if (test.sibling) {
        root.children.push_back(sibling);
    }
    LayoutInput child;
    child.id = 2;
    child.style = text_style;
    child.set_text(test.text);
    child.set_text_wrap(true);
    root.children.push_back(child);

    const LayoutEngine engine;
    const LayoutResult layout = engine.layout(root, LayoutViewport{400.0f, 300.0f});
    const tessera::ui::layout::LayoutBox* box = nullptr;
    for (const auto& candidate : layout.boxes) {
        if (candidate.id == 2) {
            box = &candidate;
        }
    }
    Painted painted;
    if (!expect(box != nullptr, "layout emitted the text box")) {
        return painted;
    }
    painted.box_width = box->bounds.width;
    painted.box_height = box->bounds.height;
    painted.box_left = box->bounds.x;

    // The line boxes layout measured at the width it gave the text (layout's measure callback and
    // this call share the deterministic stub path).
    tessera::ui::text::TextStyle measured_style;
    measured_style.font_size = kFontSize;
    TextConstraints constraints;
    constraints.wrap = true;
    constraints.max_width = box->bounds.width;
    const TextLayout measured = tessera::ui::text::layout_text(
        test.text, measured_style, StubFontMetricsProvider{}.metrics(measured_style), constraints);
    painted.measured_lines = measured.lines.size();

    Node root_node(1);
    if (test.sibling) {
        root_node.add_child(std::make_unique<Node>(3));
    }
    Node& child_node = root_node.add_child(std::make_unique<Node>(2));
    tessera::ui::layout::apply_layout(layout, root_node);
    child_node.set_element_kind("Text");
    PaintData data;
    data.text = test.text;
    child_node.set_paint_data(std::move(data));

    StubStyles styles;
    styles.set(1, test.container);
    styles.set(2, text_style);
    styles.set(3, styled({{"height", "20px"}, {"flex-shrink", "0"}}));
    RecordingSink sink;
    paint_scene(root_node, styles, sink);
    painted.runs = std::move(sink.texts);
    return painted;
}

// The painted runs grouped by line top, in emission order.
std::vector<std::vector<const RecordingSink::Run*>>
painted_lines(const std::vector<RecordingSink::Run>& runs) {
    std::vector<std::vector<const RecordingSink::Run*>> lines;
    for (const RecordingSink::Run& run : runs) {
        if (lines.empty() || !near(lines.back().front()->rect.y, run.rect.y)) {
            lines.emplace_back();
        }
        lines.back().push_back(&run);
    }
    return lines;
}

bool check_wrapped_case(const Case& test) {
    const Painted painted = paint_case(test);
    bool ok = expect(!painted.runs.empty(), "the text paints something");
    // No painted run leaves the box horizontally, and the line count is layout's.
    for (const RecordingSink::Run& run : painted.runs) {
        ok =
            expect(run.rect.x >= painted.box_left - 0.01f, "a run starts inside the content box") &&
            ok;
        ok = expect(run.rect.x + run.rect.width <= painted.box_left + painted.box_width + 0.01f,
                    "a run ends inside the content box (no horizontal overflow)") &&
             ok;
    }
    const auto lines = painted_lines(painted.runs);
    ok = expect(lines.size() == painted.measured_lines,
                "paint draws exactly the lines layout measured") &&
         ok;
    // Every non-separator byte of the text is painted once, in order. Line breaks consume the space
    // they break at (and a break inside a long word consumes none), so compare with spaces removed:
    // a lost or reordered character, or a word clipped mid-glyph, fails this.
    const auto without_spaces = [](std::string_view value) {
        std::string out;
        for (const char c : value) {
            if (c != ' ') {
                out += c;
            }
        }
        return out;
    };
    std::string rebuilt;
    for (const auto& line : lines) {
        for (const RecordingSink::Run* run : line) {
            rebuilt += run->text;
        }
    }
    ok = expect(without_spaces(rebuilt) == without_spaces(test.text),
                "every byte of the text is painted in order") &&
         ok;
    return ok;
}

} // namespace

int main() {
    // A column Stack of a fixed width: the ordinary wrap case.
    const Case column{
        "column",
        styled({{"display", "flex"}, {"flex-direction", "column"}, {"width", "200px"}}),
        std::string(kParagraph),
    };
    // A card: padding on a column of fixed width.
    const Case card{
        "card",
        styled({{"display", "flex"},
                {"flex-direction", "column"},
                {"width", "200px"},
                {"padding-left", "10px"},
                {"padding-right", "10px"},
                {"padding-top", "10px"},
                {"padding-bottom", "10px"}}),
        std::string(kParagraph),
    };
    // The reported failure: a column with a height budget. Layout measures four wrapped lines, then
    // the parent shrinks the text box to the space left under the sibling. Paint used to read that
    // one-line box and paint the paragraph as one run that left the card.
    const auto shrink_case = [](std::string text) {
        return Case{"shrunk-column",
                    styled({{"display", "flex"},
                            {"flex-direction", "column"},
                            {"width", "200px"},
                            {"height", "40px"},
                            {"min-height", "0px"}}),
                    std::move(text), true, true};
    };
    const Case shrunk = shrink_case(std::string(kParagraph));
    const Case shrunk_word = shrink_case(std::string(kLongWord));
    // A long unbreakable word in a fixed card: layout breaks it at the container width; paint must
    // take the same breaks rather than draw the whole word past the edge.
    const Case long_word{
        "long-word",
        styled({{"display", "flex"}, {"flex-direction", "column"}, {"width", "200px"}}),
        std::string(kLongWord),
    };

    bool ok = true;
    ok = check_wrapped_case(column) && ok;
    ok = check_wrapped_case(card) && ok;
    ok = check_wrapped_case(long_word) && ok;

    // The regression scenario is real: layout wrapped, the box is shorter than one and a half line
    // boxes, and paint now draws every measured line instead of one overflowing run.
    const Painted shrunk_paragraph = paint_case(shrunk);
    ok = expect(shrunk_paragraph.measured_lines > 1, "layout wraps the paragraph") && ok;
    ok = expect(shrunk_paragraph.box_height < kLineHeight * 1.5f,
                "the parent shrinks the box below the height gate") &&
         ok;
    ok = expect(painted_lines(shrunk_paragraph.runs).size() == shrunk_paragraph.measured_lines,
                "the shrunk box still paints the wrapped lines") &&
         ok;
    ok = expect(shrunk_paragraph.runs.size() > 1, "the shrunk box paints more than one run") && ok;
    ok = check_wrapped_case(shrunk) && ok;
    ok = check_wrapped_case(shrunk_word) && ok;

    // A label that fits one line keeps the single whole-text run: the fast path every one-line Text
    // paints, which is what keeps existing text goldens byte-identical.
    const Case label{
        "label",
        styled({{"display", "flex"}, {"flex-direction", "column"}, {"width", "200px"}}),
        std::string(kLabel),
    };
    const Painted one = paint_case(label);
    ok = expect(one.measured_lines == 1, "the label measures one line") && ok;
    ok = expect(one.runs.size() == 1 && one.runs.front().text == kLabel,
                "a one-line Text still paints as one whole-text run") &&
         ok;

    if (!ok) {
        tessera::testing::err() << "layout_paint_text_wrap: failed\n";
        return 1;
    }
    return 0;
}
