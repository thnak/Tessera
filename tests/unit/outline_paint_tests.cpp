// SPDX-License-Identifier: MIT
//
// `outline` and `caret-color` (issue #1311): the outline is a ring around the border box, offset
// by `outline-offset`, painted over the node's children, and its reach feeds the paint outsets so
// damage covers it; `caret-color` colours the editing caret.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/scene_style_sync.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <cmath>
#include <string>
#include <vector>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::TextDecoration;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::SceneStyleProvider;
using tessera::ui::paint::TextDraw;
using tessera::ui::style::SceneStyleTree;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool near(float a, float b) {
    return std::abs(a - b) < 0.01f;
}

struct Fill {
    Rect rect;
    Color color;
    bool ring = false;
    float radius = 0.0f;
    float width = 0.0f;
};

class RecordingSink final : public PaintSink {
public:
    void fill_rect(const Rect& rect, const Color& color) override {
        fills.push_back({rect, color, false, 0.0f, 0.0f});
    }
    void fill_rounded_rect(const Rect& rect, const Color& color, float radius) override {
        fills.push_back({rect, color, false, radius, 0.0f});
    }
    void fill_rounded_ring(const Rect& rect, const Color& color, float radius,
                           float width) override {
        fills.push_back({rect, color, true, radius, width});
    }
    void draw_text(const TextDraw&) override {}

    std::vector<Fill> fills;
};

bool same_rect(const Rect& a, const Rect& b) {
    return near(a.x, b.x) && near(a.y, b.y) && near(a.width, b.width) && near(a.height, b.height);
}

bool has_rect(const RecordingSink& sink, const Rect& rect) {
    for (const Fill& fill : sink.fills) {
        if (!fill.ring && same_rect(fill.rect, rect)) {
            return true;
        }
    }
    return false;
}

// One box at (10, 10) 100x50 with class `x`, painted through `css`.
RecordingSink paint_box(const std::string& css, bool with_child = false, float* reach = nullptr) {
    const auto sheet = tessera::ui::style::compile_stylesheet(css);
    Node root(1);
    root.set_element_kind("div");
    root.set_class_name("x");
    root.set_bounds({10, 10, 100, 50});
    if (with_child) {
        auto child = std::make_unique<Node>(2);
        child->set_element_kind("div");
        child->set_class_name("c");
        child->set_bounds({0, 0, 20, 20});
        root.add_child(std::move(child));
    }
    SceneStyleTree tree(root);
    SceneStyleProvider styles(sheet, tree);
    tessera::ui::paint::sync_scene_style(root, styles);
    if (reach != nullptr) {
        *reach = root.paint_outsets().left;
    }
    RecordingSink sink;
    tessera::ui::paint::paint_scene(root, styles, sink);
    return sink;
}

RecordingSink paint_caret(const std::string& css) {
    const auto sheet = tessera::ui::style::compile_stylesheet(css);
    Node root(1);
    root.set_element_kind("p");
    root.set_class_name("x");
    root.set_bounds({0, 0, 200, 40});
    PaintData data;
    data.text = "abcde";
    data.text_style_mut().font_size = 16.0f;
    TextDecoration decoration;
    decoration.caret_byte_offset = 3;
    data.decoration_mut() = decoration;
    root.set_paint_data(std::move(data));
    SceneStyleTree tree(root);
    SceneStyleProvider styles(sheet, tree);
    RecordingSink sink;
    tessera::ui::paint::paint_scene(root, styles, sink);
    return sink;
}

bool has_color(const RecordingSink& sink, float r, float g, float b, float a) {
    for (const Fill& fill : sink.fills) {
        if (near(fill.color.r, r) && near(fill.color.g, g) && near(fill.color.b, b) &&
            near(fill.color.a, a)) {
            return true;
        }
    }
    return false;
}

} // namespace

int main() {
    check(paint_box(".x{width:100px}").fills.empty(), "a node without an outline paints nothing");

    {
        const RecordingSink sink = paint_box(".x{outline:2px solid #ff0000}");
        check(sink.fills.size() == 4, "a square outline is four strips");
        check(has_rect(sink, {8, 8, 104, 2}), "top strip hugs the border box from outside");
        check(has_rect(sink, {110, 10, 2, 50}), "right strip");
        check(has_rect(sink, {8, 60, 104, 2}), "bottom strip");
        check(has_rect(sink, {8, 10, 2, 50}), "left strip");
        check(has_color(sink, 1, 0, 0, 1), "the outline takes its colour");
    }
    {
        const RecordingSink sink =
            paint_box(".x{outline-style:solid;outline-width:2px;outline-offset:4px}");
        check(has_rect(sink, {4, 4, 112, 2}), "outline-offset moves the ring outward");
        check(has_color(sink, 0, 0, 0, 1), "outline-color defaults to currentColor");
    }
    {
        const RecordingSink sink =
            paint_box(".x{color:#0000ff;outline:solid thick;outline-offset:-5px}");
        check(!sink.fills.empty(), "a negative offset equal to the width still paints");
        check(has_color(sink, 0, 0, 1, 1), "currentColor follows the text colour");
    }
    check(paint_box(".x{outline:2px}").fills.empty(),
          "the shorthand resets the style to none, so a width alone paints nothing");
    check(paint_box(".x{outline:none}").fills.empty(), "outline: none paints nothing");
    check(paint_box(".x{outline:0 solid red}").fills.empty(), "a zero width paints nothing");
    check(paint_box(".x{outline:2px solid transparent}").fills.empty(),
          "a transparent outline paints nothing");
    check(!paint_box(".x{outline:2px dashed red}").fills.empty(),
          "a dashed outline paints (as one solid line)");
    check(paint_box(".x{outline:2px solid red;opacity:0}").fills.empty(),
          "opacity 0 hides the outline too");

    {
        const RecordingSink sink = paint_box(".x{outline:2px solid #00ff00;border-radius:6px}");
        check(sink.fills.size() == 1 && sink.fills[0].ring, "a rounded box gets one ring");
        check(sink.fills.size() == 1 && near(sink.fills[0].width, 2.0f) &&
                  near(sink.fills[0].radius, 8.0f),
              "the ring follows the radius plus the gap and the line");
        check(sink.fills.size() == 1 && same_rect(sink.fills[0].rect, {8, 8, 104, 54}),
              "the ring's outer box");
    }
    {
        // The outline lies over the children: it is the last thing painted.
        const RecordingSink sink =
            paint_box(".x{outline:2px solid #ff0000}.c{background-color:#0000ff}", true);
        check(sink.fills.size() == 5, "child background plus four strips");
        check(!sink.fills.empty() && near(sink.fills.front().color.b, 1.0f),
              "the child paints first");
        check(!sink.fills.empty() && near(sink.fills.back().color.r, 1.0f),
              "the outline paints after the child");
    }
    {
        float reach = 0.0f;
        paint_box(".x{outline:3px solid red;outline-offset:2px}", false, &reach);
        check(near(reach, 5.0f), "the paint outsets cover width plus offset");
        paint_box(".x{outline:3px solid red;outline-offset:-9px}", false, &reach);
        check(near(reach, 0.0f), "a negative offset beyond the width reaches nowhere");
        paint_box(".x{width:10px}", false, &reach);
        check(near(reach, 0.0f), "no outline, no reach");
    }

    {
        // A utility-class build writes radii in rem; they are 16px each.
        const RecordingSink sink = paint_box(".x{background-color:red;border-radius:0.5rem}");
        check(!sink.fills.empty() && near(sink.fills.front().radius, 8.0f), "a rem radius");
    }

    const std::string text = ".x{color:#0000ff;font-size:16px}";
    check(has_color(paint_caret(text), 0, 0, 1, 1),
          "caret-color auto: the caret is the text color");
    check(has_color(paint_caret(text + ".x{caret-color:#ff0000}"), 1, 0, 0, 1),
          "a declared caret-color colours the caret");
    check(!has_color(paint_caret(text + ".x{caret-color:#ff0000}"), 0, 0, 1, 1),
          "the caret is not also drawn in the text color");
    check(has_color(paint_caret(text + ".x{caret-color:currentColor}"), 0, 0, 1, 1),
          "caret-color: currentColor is the text color");
    check(paint_caret(text + ".x{caret-color:transparent}").fills.empty(),
          "a transparent caret paints no rectangle");

    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "outline_paint: ok\n";
    return 0;
}
