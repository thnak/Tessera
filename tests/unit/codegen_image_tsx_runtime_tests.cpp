// SPDX-License-Identifier: MIT
//
// `<img srcSet sizes>` from TSX, end to end (#1299). `ImageTsxGallery.g.hpp` is generated at build
// time from a lowercase `<img>` that the alias rewrite folds onto `Image` (codegen_image_tsx_emit);
// this test compiles that header, builds the component and paints the scene. It exists to make the
// generated C++ a compiler-checked artifact: the emitter that wrote `ImageSourceCandidate{...}`
// grew stale when the struct gained `media`/`media_matches` (#1339), and a string-matching unit
// test could not see it. Here the generated payload must compile and select the right candidate by
// `sizes`.
//
// The scene is laid out by hand (the component builds a tree; the test assigns bounds and paints),
// so the assertion is about the paint selection, not layout.

#include "GalleryImg.hpp"
#include "tessera/ui/paint/image_media.hpp"
#include "tessera/ui/paint/image_source.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <iostream>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
namespace paint = tessera::ui::paint;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::PaintKind;
using tessera::ui::style::ComputedStyle;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        ++failures;
    }
}

class StubStyles final : public paint::StyleProvider {
public:
    [[nodiscard]] ComputedStyle compute(const Node& /*node*/) override {
        return {};
    }
};

struct RecordingSink final : paint::PaintSink {
    void fill_rect(const rhi::Rect& /*rect*/, const rhi::Color& /*color*/) override {}
    void fill_rounded_rect(const rhi::Rect& /*rect*/, const rhi::Color& /*color*/,
                           float /*radius*/) override {}
    void fill_rounded_ring(const rhi::Rect& /*rect*/, const rhi::Color& /*color*/, float /*radius*/,
                           float /*width*/) override {}
    void draw_image(const paint::ImageDraw& draw) override {
        draws.push_back(draw);
    }
    std::vector<paint::ImageDraw> draws;
};

// Paints `root` under one media context / device scale and returns the record.
std::vector<paint::ImageDraw> paint_under(const Node& root, double viewport_width, float dpr) {
    paint::ImageMediaQueryCache media_cache;
    paint::PaintContext context;
    context.device_scale = dpr;
    context.image_media = &media_cache;
    context.media.viewport_width = viewport_width;
    StubStyles styles;
    RecordingSink sink;
    paint::paint_scene(root, styles, sink, context);
    return std::move(sink.draws);
}

void test_generated_img_selects_by_sizes() {
    demo::GalleryImg component;
    tessera::ui::Node root(900);
    component.build(root);
    check(root.children().size() == 1, "the component builds one root view");
    if (root.children().empty()) {
        return;
    }
    Node& view = *root.children().front();
    check(view.children().size() == 1, "the view holds the image");
    if (view.children().empty()) {
        return;
    }
    Node& image = *view.children().front();
    check(image.paint_data().has_value(), "the img node carries a paint payload");
    if (!image.paint_data().has_value()) {
        return;
    }
    const auto& payload = *image.paint_data();
    check(payload.kind == PaintKind::Image, "the payload kind is Image");
    check(payload.image().sources.has_value(), "the payload carries a candidate list");
    if (!payload.image().sources.has_value()) {
        return;
    }
    const paint::ResponseSources& sources = *payload.image().sources;
    check(sources.count == 2, "both srcSet candidates are emitted");
    check(sources.group_sizes[0] == "(min-width: 800px) 50vw, 100vw",
          "the sizes text reaches the payload");

    // A 400 px box. At a 1200 px viewport the first sizes entry matches: 50vw = 600 px, so the
    // 400w file is density 400/600 = 0.67 and the 800w file is 1.33 -- at DPR 2 the 800w file wins.
    // At a 600 px viewport the fallback 100vw = 600 px applies (same width here), so the test is
    // about the condition matching, which the source selection then uses.
    image.set_bounds({0.0f, 0.0f, 400.0f, 400.0f});
    const auto wide = paint_under(root, 1200.0, 2.0f);
    check(wide.size() == 1, "the wide paint emits one image draw");
    if (wide.size() == 1) {
        check(wide.front().asset == "assets/scenes/b.png",
              "sizes 50vw at 1200 px / DPR 2 selects the 800w file");
        check(wide.front().sources.size() == 2, "the draw carries the fallback chain");
    }
}

void test_generated_img_selects_a_narrow_source() {
    // A 100 px box at DPR 1 with the same generated payload: sizes at a 1200 px viewport gives
    // 600 px, so 400w is density 0.67 and 800w is 1.33; the smallest that covers DPR 1 is 400w
    // (0.67 does not cover 1, so both are "not covering" -- the largest is chosen per the
    // selector's rule). Pinning this documents that generated payloads behave like hand-built ones.
    demo::GalleryImg component;
    tessera::ui::Node root(901);
    component.build(root);
    if (root.children().empty() || root.children().front()->children().empty()) {
        check(false, "narrow: the generated tree is not shaped as expected");
        return;
    }
    Node& image = *root.children().front()->children().front();
    image.set_bounds({0.0f, 0.0f, 100.0f, 100.0f});
    const auto draws = paint_under(root, 1200.0, 1.0f);
    check(draws.size() == 1, "the narrow paint emits one image draw");
    if (draws.size() == 1) {
        check(draws.front().asset == "assets/scenes/b.png",
              "with nothing covering DPR 1 at 600 px sizes, the larger candidate is used");
    }
}

} // namespace

int main() {
    test_generated_img_selects_by_sizes();
    test_generated_img_selects_a_narrow_source();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "codegen image tsx runtime: ok\n";
    return 0;
}
