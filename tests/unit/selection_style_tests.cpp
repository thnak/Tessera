// SPDX-License-Identifier: MIT
//
// `::selection` (stylesheet-v1 section 6.2): a rule whose subject is `::selection` never styles
// the element itself, matches through the pseudo-element query, and its `background-color` fills
// a text selection at paint time. Without such a rule the engine's default fill (the text color at
// 0.35 alpha) is unchanged. A declared `color` recolours the selected glyphs only; with no
// declaration the glyphs paint in the element colour exactly as before (deterministic stub metrics:
// 8 px per byte at font-size 16).

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"
#include "tessera/ui/style/selector/selector.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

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

struct DrawnText {
    std::string text;
    Rect rect;
    Color color;
};

class FillSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const Color& color) override {
        fills.push_back(color);
    }
    void fill_rounded_rect(const Rect& rect, const Color& color, float) override {
        fill_rect(rect, color);
    }
    void draw_text(const TextDraw& run) override {
        texts.push_back(DrawnText{std::string(run.text), run.rect, run.color});
    }

    std::vector<Color> fills;
    std::vector<DrawnText> texts;
};

// A text node of class `x` with bytes 1..3 selected, painted through `css`. Returns the fills the
// sink saw; the caret is one of them, so tests look for the selection by its alpha/color.
FillSink paint_selected_sink(const std::string& css, const std::string& text = "abcde",
                             std::size_t selection_begin = 1, std::size_t selection_end = 3) {
    const auto sheet = tessera::ui::style::compile_stylesheet(css);
    Node root(1);
    root.set_element_kind("p");
    root.set_class_name("x");
    root.set_bounds({0, 0, 200, 40});
    PaintData data;
    data.text = text;
    data.text_style_mut().font_size = 16.0f;
    TextDecoration decoration;
    decoration.caret_byte_offset = selection_end;
    decoration.selection_begin = selection_begin;
    decoration.selection_end = selection_end;
    data.decoration_mut() = decoration;
    root.set_paint_data(std::move(data));
    SceneStyleTree tree(root);
    SceneStyleProvider styles(sheet, tree);
    FillSink sink;
    tessera::ui::paint::paint_scene(root, styles, sink);
    return sink;
}

std::vector<Color> paint_selected(const std::string& css) {
    return paint_selected_sink(css).fills;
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

bool near_color(const Color& color, float r, float g, float b, float a) {
    return near(color.r, r) && near(color.g, g) && near(color.b, b) && near(color.a, a);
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

    // `::selection { color }`: the selected glyphs take the declared colour, the rest keep the
    // element colour (blue here), and the background fill is unaffected by the declaration.
    {
        const FillSink sink = paint_selected_sink(base + ".x::selection{color:#ffffff}");
        check(sink.texts.size() == 3, "::selection color splits the line at the selection edges");
        if (sink.texts.size() == 3) {
            check(sink.texts[0].text == "a" && near_color(sink.texts[0].color, 0, 0, 1, 1) &&
                      near(sink.texts[0].rect.x, 0.0f),
                  "glyphs before the selection keep the element colour");
            check(sink.texts[1].text == "bc" && near_color(sink.texts[1].color, 1, 1, 1, 1) &&
                      near(sink.texts[1].rect.x, 8.0f) && near(sink.texts[1].rect.width, 16.0f),
                  "selected glyphs take the ::selection colour at their visual position");
            check(sink.texts[2].text == "de" && near_color(sink.texts[2].color, 0, 0, 1, 1) &&
                      near(sink.texts[2].rect.x, 24.0f),
                  "glyphs after the selection keep the element colour");
        }
        check(has_fill(sink.fills, 0, 0, 1, 0.35f),
              "a ::selection color declaration leaves the default background fill alone");
    }

    // No `color` declared in `::selection`: one unsplit run in the element colour, exactly as
    // before this slice (the inherited colour must not trigger a split).
    {
        const FillSink sink = paint_selected_sink(base + ".x::selection{background-color:#ff0000}");
        check(sink.texts.size() == 1 && sink.texts[0].text == "abcde" &&
                  near_color(sink.texts[0].color, 0, 0, 1, 1) &&
                  near(sink.texts[0].rect.width, 40.0f),
              "an undeclared ::selection color paints one unsplit element-colour run");
    }
    {
        const FillSink sink = paint_selected_sink(base);
        check(sink.texts.size() == 1 && sink.texts[0].text == "abcde" &&
                  near_color(sink.texts[0].color, 0, 0, 1, 1),
              "without a ::selection rule the glyphs keep the element colour");
    }

    // The declared alpha is kept, and a declared `transparent` hides the selected glyphs.
    {
        const FillSink sink = paint_selected_sink(base + ".x::selection{color:#00ff0080}");
        check(sink.texts.size() == 3 && near_color(sink.texts[1].color, 0, 1, 0, 128.0f / 255.0f),
              "the declared ::selection color alpha is kept");
    }
    {
        const FillSink sink = paint_selected_sink(base + ".x::selection{color:transparent}");
        check(sink.texts.size() == 3 && near_color(sink.texts[1].color, 0, 0, 0, 0),
              "a transparent ::selection color paints the selected glyphs transparent");
    }

    // `currentColor` in `::selection { color }` is the element's own colour: no split, one run.
    {
        const FillSink sink = paint_selected_sink(base + ".x::selection{color:currentColor}");
        check(sink.texts.size() == 1 && sink.texts[0].text == "abcde" &&
                  near_color(sink.texts[0].color, 0, 0, 1, 1),
              "::selection color: currentColor keeps the plain unsplit emission");
    }

    // A selection covering the whole line recolours everything; a class-mismatched rule paints
    // nothing.
    {
        const FillSink sink =
            paint_selected_sink(base + ".x::selection{color:#ffffff}", "abcde", 0, 5);
        check(sink.texts.size() == 1 && sink.texts[0].text == "abcde" &&
                  near_color(sink.texts[0].color, 1, 1, 1, 1),
              "a whole-line selection recolours every glyph");
    }
    {
        const FillSink sink = paint_selected_sink(base + ".y::selection{color:#ffffff}");
        check(sink.texts.size() == 1 && near_color(sink.texts[0].color, 0, 0, 1, 1),
              "a ::selection color for another class does not apply");
    }

    // RTL: the Hebrew run is painted in visual order; a logical selection over its first two
    // letters lands on the visual right edge in the selection colour, the third letter (visual
    // left) keeps the element colour. Each Hebrew letter measures 8 px with the stub metrics.
    {
        const std::string hebrew = "\xD7\x90\xD7\x91\xD7\x92";
        const FillSink sink =
            paint_selected_sink(base + ".x::selection{color:#ffffff}", hebrew, 0, 4);
        check(sink.texts.size() == 2, "an RTL split emits the selected and unselected parts");
        if (sink.texts.size() == 2) {
            // Visual order: the unselected last letter is the run's visual left edge; the selected
            // first two letters occupy the visual right edge in the selection colour.
            check(sink.texts[0].text == "\xD7\x92" && near_color(sink.texts[0].color, 0, 0, 1, 1) &&
                      near(sink.texts[0].rect.x, 0.0f),
                  "unselected RTL glyphs keep the element colour at the visual left edge");
            check(sink.texts[1].text == "\xD7\x90\xD7\x91" &&
                      near_color(sink.texts[1].color, 1, 1, 1, 1) &&
                      near(sink.texts[1].rect.x, 8.0f),
                  "selected RTL glyphs take the ::selection colour at the visual right edge");
        }
    }

    check(supports("::selection"), "@supports selector(::selection) is true");
    check(supports(".a::selection"), "a compound ::selection selector is supported");
    check(supports("::placeholder"), "@supports selector(::placeholder) is true");
    check(!supports("::before") && !supports("::after"),
          "the other parse-only pseudo-elements stay unsupported");

    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "selection_style: ok\n";
    return 0;
}
