// SPDX-License-Identifier: MIT
//
// The app host's layout input carries a Text's inline-span runs (issue #1004 and #1031). This is
// the end-to-end probe for the layout side: a shrunk `sub`/`sup`/`small` span must reach the Yoga
// measure callback through `LayoutInput::text_runs`, or the paragraph wraps as if every byte were
// the paragraph's size. The paint side builds its own table, so a unit paint test cannot see this.
//
// Deterministic: the default stub metrics (font size / 2 per byte) and no font files.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <memory>
#include <string>

namespace {

using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;
using tessera::ui::PaintSpan;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::TextDraw;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "text_span_layout: " << message << "\n";
        ++failures;
    }
}

struct NullSink final : PaintSink {
    void fill_rect(const tessera::rendering::rhi::Rect&,
                   const tessera::rendering::rhi::Color&) override {}
    void fill_rounded_rect(const tessera::rendering::rhi::Rect&,
                           const tessera::rendering::rhi::Color&, float) override {}
    void draw_text(const TextDraw&) override {}
};

struct Scene {
    std::unique_ptr<Node> root;
    Node* text = nullptr;
};

// A 60 px Text holding "aaaa bbbb"; the last word is the span at `span_font_size` px.
Scene make_scene(const char* span_font_size) {
    Scene scene;
    scene.root = std::make_unique<Node>(1);
    scene.root->set_element_kind("View");
    scene.root->set_inline_style_text("width", "100px");
    scene.root->set_inline_style_text("height", "200px");

    auto text = std::make_unique<Node>(2);
    scene.text = text.get();
    text->set_element_kind("Text");
    text->set_inline_style_text("width", "60px");
    PaintData payload;
    payload.kind = PaintKind::Text;
    payload.text = "aaaa bbbb";
    payload.spans_mut() = {PaintSpan{3, 5, 9}};
    text->set_paint_data(std::move(payload));

    auto span = std::make_unique<Node>(3);
    span->set_element_kind("Text");
    span->set_inline_style_text("font-size", span_font_size);
    span->set_inline_style_text("color", "#000000");
    text->add_child(std::move(span));
    scene.root->add_child(std::move(text));
    return scene;
}

float laid_out_height(Scene& scene) {
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    tessera::app::HostConfig config;
    config.width = 200.0f;
    config.height = 200.0f;
    tessera::app::AppHost host(*scene.root, tessera::ui::style::compile_stylesheet(""), loop,
                               config);
    NullSink sink;
    (void)host.begin_frame(1.0 / 60.0);
    (void)host.paint(sink);
    host.end_frame();
    return scene.text->bounds().height;
}

} // namespace

int main() {
    // 16 px text advances 8 px per byte: "aaaa bbbb" is 72 px and must wrap in a 60 px box.
    Scene plain = make_scene("16px");
    float two_lines = laid_out_height(plain);
    // At 8 px the span advances 4 px per byte: 40 + 16 = 56 px fits one line.
    Scene shrunk = make_scene("8px");
    float one_line = laid_out_height(shrunk);
    check(one_line < two_lines - 1.0f,
          "a shrunk span reaches the layout measure and removes a wrapped line (one " +
              std::to_string(one_line) + " px vs " + std::to_string(two_lines) + " px)");
    return failures == 0 ? 0 : 1;
}
