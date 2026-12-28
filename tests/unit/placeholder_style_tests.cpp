// SPDX-License-Identifier: MIT
//
// `::placeholder`: its `color` and `opacity` paint the placeholder of an empty field, over the
// user-agent sheet's `#757575` as in Chrome.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"
#include "tessera/ui/style/stylesheet/ua_stylesheet.hpp"

#include <array>
#include <cmath>
#include <optional>
#include <string>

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

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

class TextSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const Color&) override {}
    void fill_rounded_rect(const Rect&, const Color&, float) override {}
    void draw_text(const TextDraw& run) override {
        color = run.color;
        text = std::string(run.text);
    }

    std::optional<Color> color;
    std::string text;
};

// An empty field of class `x` with the placeholder "Name", painted through `css` over the
// user-agent sheet, the way the app host builds its cascade.
TextSink paint(const std::string& css, const std::string& value = {}) {
    namespace style = tessera::ui::style;
    const style::PreparedStyleSheet author = style::prepare_stylesheet(css);
    const style::CompiledStyleSheet sheet(
        std::array{style::StylesheetSource{"user-agent", &style::ua_prepared_stylesheet(),
                                           style::Origin::UserAgent, false},
                   style::StylesheetSource{"author", &author, style::Origin::Author, false}});
    Node root(1);
    root.set_element_kind("TextInput");
    root.set_class_name("x");
    root.set_bounds({0, 0, 200, 40});
    PaintData data;
    data.text = value;
    data.text_style_mut().font_size = 16.0f;
    TextDecoration decoration;
    decoration.placeholder = "Name";
    data.decoration_mut() = decoration;
    root.set_paint_data(std::move(data));
    SceneStyleTree tree(root);
    SceneStyleProvider styles(sheet, tree);
    TextSink sink;
    tessera::ui::paint::paint_scene(root, styles, sink);
    return sink;
}

bool is(const TextSink& sink, float r, float g, float b, float a) {
    const auto near = [](float x, float y) { return std::abs(x - y) < 0.01f; };
    return sink.color.has_value() && near(sink.color->r, r) && near(sink.color->g, g) &&
           near(sink.color->b, b) && near(sink.color->a, a);
}

} // namespace

int main() {
    const std::string base = ".x{color:#0000ff;font-size:16px}";
    constexpr float kGrey = 117.0f / 255.0f;

    const TextSink plain = paint(base);
    check(plain.text == "Name" && is(plain, kGrey, kGrey, kGrey, 1),
          "without an author rule the placeholder is Chrome's grey, not the text colour");
    check(is(paint(base + ".x::placeholder{color:#ff0000}"), 1, 0, 0, 1),
          "a declared colour paints the placeholder");
    check(is(paint(base + "TextInput::placeholder{color:#00ff00}"), 0, 1, 0, 1),
          "an author type selector wins over the user-agent one");
    check(is(paint(base + ".x::placeholder{color:currentColor}"), 0, 0, 1, 1),
          "currentColor is the field's text colour");
    check(is(paint(base + ".x::placeholder{opacity:0.5}"), kGrey, kGrey, kGrey, 0.5f),
          "opacity multiplies the default grey");
    check(is(paint(base + ".x::placeholder{color:#ff0000;opacity:0.5}"), 1, 0, 0, 0.5f),
          "opacity multiplies a declared colour");
    check(is(paint(base + ".y::placeholder{color:#ff0000}"), kGrey, kGrey, kGrey, 1),
          "a rule for another class does not apply");

    check(is(paint(".x{color:#0000ff;--muted:#ff0000}.x::placeholder{color:var(--muted)}"), 1, 0, 0,
             1),
          "a theme token on the field reaches the placeholder");

    const TextSink typed = paint(base + ".x::placeholder{color:#ff0000}", "abc");
    check(typed.text == "abc" && is(typed, 0, 0, 1, 1), "a value keeps the element colour");

    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "placeholder_style: ok\n";
    return 0;
}
