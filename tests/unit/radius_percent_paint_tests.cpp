// SPDX-License-Identifier: MIT
//
// Percentage `border-radius`: the corner resolves against the box, so `50%` on a square is a circle
// and on any other box an ellipse, as in Chromium (CSS Backgrounds 3 section 5.1).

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
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::SceneStyleProvider;
using tessera::ui::paint::ShapeClipDraw;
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

class RecordingSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const Color&) override {
        radii.push_back(0.0f);
    }
    void fill_rounded_rect(const Rect&, const Color&, float radius) override {
        radii.push_back(radius);
    }
    void push_shape_clip(const ShapeClipDraw& clip) override {
        shapes.push_back(clip.record);
    }
    void draw_text(const TextDraw&) override {}

    std::vector<float> radii;
    std::vector<tessera::rendering::gpu::clip::ClipRecord> shapes;
};

RecordingSink paint_box(const std::string& css, float width, float height) {
    const auto sheet = tessera::ui::style::compile_stylesheet(css);
    Node root(1);
    root.set_element_kind("div");
    root.set_class_name("x");
    root.set_bounds({0, 0, width, height});
    SceneStyleTree tree(root);
    SceneStyleProvider styles(sheet, tree);
    tessera::ui::paint::sync_scene_style(root, styles);
    RecordingSink sink;
    tessera::ui::paint::paint_scene(root, styles, sink);
    return sink;
}

float fill_radius(const std::string& radius, float width, float height) {
    const RecordingSink sink =
        paint_box(".x{background-color:red;border-radius:" + radius + "}", width, height);
    return sink.radii.size() == 1 ? sink.radii.front() : -1.0f;
}

} // namespace

int main() {
    check(near(fill_radius("50%", 40, 40), 20.0f), "50% of a square is a circle");
    check(near(fill_radius("25%", 40, 40), 10.0f), "25% of a square");
    check(near(fill_radius("100%", 40, 40), 20.0f), "over-large corners shrink to half the box");
    check(near(fill_radius("8px", 100, 40), 8.0f), "a px radius is unchanged");
    {
        const RecordingSink sink = paint_box(".x{background-color:red;border-radius:50%}", 100, 40);
        using Kind = tessera::rendering::gpu::clip::RecordKind;
        check(sink.shapes.size() == 1 &&
                  sink.shapes[0].kind == static_cast<std::uint32_t>(Kind::Ellipse) &&
                  near(sink.shapes[0].width, 100.0f) && near(sink.shapes[0].height, 40.0f),
              "50% of a non-square box is an ellipse");
    }
    {
        const RecordingSink sink = paint_box(".x{background-color:red;border-radius:20%}", 100, 40);
        check(sink.shapes.size() == 1 && near(sink.shapes[0].radii[0], 20.0f) &&
                  near(sink.shapes[0].radii[4], 8.0f),
              "20% of a non-square box has elliptical corners");
    }
    return failures == 0 ? 0 : 1;
}
