// SPDX-License-Identifier: MIT
//
// The logical inline paddings move a leaf's glyphs as the physical ones do: layout already grows
// the box for them, so the text must start inside them.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/scene_style_sync.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <cmath>
#include <optional>
#include <string>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::SceneStyleProvider;
using tessera::ui::paint::TextDraw;
using tessera::ui::style::SceneStyleTree;

int failures = 0;

class RecordingSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const Color&) override {}
    void fill_rounded_rect(const Rect&, const Color&, float) override {}
    void draw_text(const TextDraw& draw) override {
        text = draw.rect;
    }

    std::optional<Rect> text;
};

// Where the glyph run of a 200x40 Text leaf under `css` starts.
float text_x(const std::string& css) {
    const auto sheet = tessera::ui::style::compile_stylesheet(css);
    Node root(1);
    root.set_element_kind("p");
    root.set_class_name("x");
    root.set_bounds({0, 0, 200, 40});
    PaintData data;
    data.text = "ab";
    data.text_style_mut().font_size = 16.0f;
    root.set_paint_data(std::move(data));
    SceneStyleTree tree(root);
    SceneStyleProvider styles(sheet, tree);
    tessera::ui::paint::sync_scene_style(root, styles);
    RecordingSink sink;
    tessera::ui::paint::paint_scene(root, styles, sink);
    return sink.text ? sink.text->x : -1.0f;
}

void expect_same(const std::string& logical, const std::string& physical,
                 const std::string& message) {
    const float got = text_x(".x{" + logical + "}");
    const float want = text_x(".x{" + physical + "}");
    if (std::abs(got - want) > 0.01f) {
        tessera::testing::err() << "FAIL: " << message << ": " << got << " != " << want << "\n";
        ++failures;
    }
}

} // namespace

int main() {
    expect_same("padding-inline:20px", "padding-left:20px;padding-right:20px", "padding-inline");
    expect_same("padding-inline-start:20px", "padding-left:20px", "inline start, ltr");
    expect_same("direction:rtl;padding-inline-start:30px", "direction:rtl;padding-right:30px",
                "inline start, rtl");
    expect_same("direction:rtl;padding-inline-end:30px", "direction:rtl;padding-left:30px",
                "inline end, rtl");
    expect_same("padding-left:5px;padding-inline-start:20px", "padding-left:20px",
                "the logical longhand wins, as in layout");
    return failures == 0 ? 0 : 1;
}
