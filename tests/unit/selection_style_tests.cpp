// SPDX-License-Identifier: MIT
//
// `::selection` (stylesheet-v1 section 6.2): a rule whose subject is `::selection` never styles
// the element itself, matches through the pseudo-element query, and its `background-color` fills
// a text selection at paint time. Without such a rule the engine's default fill (the text color at
// 0.35 alpha) is unchanged.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"
#include "tessera/ui/style/scene_style.hpp"
#include "tessera/ui/style/selector.hpp"

#include <cmath>
#include <memory>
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

class FillSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const Color& color) override {
        fills.push_back(color);
    }
    void fill_rounded_rect(const Rect& rect, const Color& color, float) override {
        fill_rect(rect, color);
    }
    void draw_text(const TextDraw&) override {}

    std::vector<Color> fills;
};

// A text node of class `x` with bytes 1..3 selected, painted through `css`. Returns the fills the
// sink saw; the caret is one of them, so tests look for the selection by its alpha/color.
std::vector<Color> paint_selected(const std::string& css) {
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
    decoration.selection_begin = 1;
    decoration.selection_end = 3;
    data.decoration_mut() = decoration;
    root.set_paint_data(std::move(data));
    SceneStyleTree tree(root);
    SceneStyleProvider styles(sheet, tree);
    FillSink sink;
    tessera::ui::paint::paint_scene(root, styles, sink);
    return sink.fills;
}

bool near(float a, float b) {
    return std::abs(a - b) < 0.01f;
}

bool has_fill(const std::vector<Color>& fills, float r, float g, float b, float a) {
    for (const Color& color : fills) {
        if (near(color.r, r) && near(color.g, g) && near(color.b, b) && near(color.a, a)) {
            return true;
        }
    }
    return false;
}

bool supports(const char* selector) {
    return tessera::ui::style::selector_supported(selector);
}

} // namespace

int main() {
    const std::string base = ".x{color:#0000ff;font-size:16px}";

    check(has_fill(paint_selected(base), 0, 0, 1, 0.35f),
          "no ::selection rule keeps the default fill (text color at 0.35 alpha)");
    check(has_fill(paint_selected(base + ".x::selection{background-color:#ff0000}"), 1, 0, 0, 1),
          "a declared ::selection background-color fills the selection");
    check(
        !has_fill(paint_selected(base + ".x::selection{background-color:#ff0000}"), 0, 0, 1, 0.35f),
        "the default fill is replaced, not drawn as well");
    check(has_fill(paint_selected(base + ".x::selection{color:#ffffff}"), 0, 0, 1, 0.35f),
          "a ::selection rule that declares no background keeps the default fill");
    check(
        has_fill(paint_selected(base + ".y::selection{background-color:#ff0000}"), 0, 0, 1, 0.35f),
        "a ::selection rule for another class does not apply");
    check(has_fill(paint_selected(base + ".x::selection{background-color:#ff0000}"
                                         ".x::selection{background-color:#00ff00}"),
                   0, 1, 0, 1),
          "the later equal-specificity ::selection rule wins");
    check(has_fill(paint_selected(base + ".x::selection{background-color:#ff0000}"
                                         "p.x::selection{background-color:#00ff00}"),
                   0, 1, 0, 1),
          "specificity decides between ::selection rules");
    check(has_fill(paint_selected(base + ".x::selection{background-color:#ff000080}"), 1, 0, 0,
                   128.0f / 255.0f),
          "the declared alpha is kept");

    {
        // The pseudo-element rule never styles the element itself.
        const auto sheet = tessera::ui::style::compile_stylesheet(
            base + ".x::selection{background-color:#ff0000}");
        Node root(1);
        root.set_element_kind("p");
        root.set_class_name("x");
        SceneStyleTree tree(root);
        const auto style = tree.compute(sheet, root);
        check(!style.contains("background-color"),
              "a ::selection rule does not declare the element's own background-color");
        const auto* view = tree.view(root);
        check(view != nullptr &&
                  sheet.compute_pseudo_element(*view, "selection", style).has_value(),
              "compute_pseudo_element finds the ::selection rule");
        check(view != nullptr && !sheet.compute_pseudo_element(*view, "placeholder", style),
              "an unrelated pseudo-element finds nothing");
    }

    check(supports("::selection"), "@supports selector(::selection) is true");
    check(supports(".a::selection"), "a compound ::selection selector is supported");
    check(!supports("::before") && !supports("::after") && !supports("::placeholder"),
          "the other parse-only pseudo-elements stay unsupported");

    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "selection_style: ok\n";
    return 0;
}
