// SPDX-License-Identifier: MIT
//
// Mode-(a) path painting through the Canvas seam (issue #1723): a foreign surface emits one
// filled contour as one PaintSink::draw_path in its node's paint slot. Split from
// canvas_surface_tests.cpp at the source-size limit as its own translation unit sharing the
// recording-sink fixture through paint_cache_test_support.hpp's OrderSink pattern below.

#include "paint_cache_test_support.hpp"
#include "tessera/rendering/path/path_model.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/canvas/canvas_host.hpp"
#include "tessera/ui/canvas/canvas_surface.hpp"
#include "tessera/ui/paint/path_draw.hpp"
#include "tessera/ui/scene/node_builder.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {

namespace canvas = tessera::ui::canvas;
using namespace paint_cache_test;

// Records the order letters plus the last path draw, so the slot and the one-draw contour are
// both observable without a rasterizer.
class PathOrderSink final : public PaintSink {
public:
    void fill_rect(const Rect& rect, const Color& color) override {
        (void)rect;
        order += (color.r > 0.9f && color.g < 0.1f && color.b < 0.1f) ? 'C' : 'F';
    }
    void fill_rounded_rect(const Rect&, const Color&, float) override {
        order += 'R';
    }
    [[nodiscard]] bool supports_path() const override {
        return true;
    }
    void draw_path(const tessera::ui::paint::PathDraw& draw) override {
        order += 'P';
        path_rect = draw.rect;
        path_segments = draw.segments.size();
        path_fill = draw.fill;
    }

    std::string order;
    Rect path_rect{};
    std::size_t path_segments = 0;
    std::optional<Color> path_fill;
};

// A mode-(a) surface painting one filled contour (issue #1723): the smallest useful shape a
// foreign painter emits instead of thousands of scanline rects.
class ContourSurface final : public canvas::CanvasSurface {
public:
    void draw(tessera::ui::paint::PaintSink& sink,
              const canvas::CanvasDrawContext& context) const override {
        using tessera::rendering::path::SegmentKind;
        static const std::vector<tessera::rendering::path::PathSegment> kContour = {
            {SegmentKind::move_to, {context.bounds.x + 2.0f, context.bounds.y + 2.0f}, {}, {}},
            {SegmentKind::line_to, {context.bounds.x + 30.0f, context.bounds.y + 2.0f}, {}, {}},
            {SegmentKind::line_to, {context.bounds.x + 16.0f, context.bounds.y + 26.0f}, {}, {}},
            {SegmentKind::close, {}, {}, {}},
        };
        tessera::ui::paint::PathDraw draw;
        draw.rect = context.bounds;
        draw.segments = kContour;
        draw.fill = Color{0.2f, 0.4f, 0.8f, context.opacity};
        draw.path_id = 42;
        draw.path_version = 1;
        sink.draw_path(draw);
    }
};

struct Scene {
    Node root{1};
    Node* canvas_node = nullptr;
    CountingStyles styles;
    canvas::CanvasHost host;

    Scene() {
        root.set_bounds({0, 0, 200, 100});
        canvas_node = &root.add_child(std::make_unique<Node>(2));
        canvas_node->set_element_kind(tessera::ui::ElementKind::Canvas);
        canvas_node->set_bounds({10, 10, 64, 32});
        styles.set(1, styled({{"background-color", "#101010"}}));
        styles.set(2, styled({{"background-color", "#202020"},
                              {"overflow-x", "hidden"},
                              {"overflow-y", "hidden"}}));
    }
};

bool test_path_surface_paints_one_contour() {
    Scene s;
    ContourSurface surface;
    (void)s.host.register_surface(surface, *s.canvas_node);
    clear_all(s.root);
    PathOrderSink sink;
    PaintContext context;
    context.node_hook = &s.host;
    (void)paint_scene(s.root, s.styles, sink, context);
    // root F, canvas node F (background) then P (the contour).
    bool ok = expect(sink.order == "FFP", "the contour paints in the surface's slot as one draw");
    ok = expect(sink.path_segments == 4, "all four contour commands ride one draw") && ok;
    ok = expect(sink.path_fill.has_value(), "the contour carries its fill") && ok;
    return ok;
}

} // namespace

int main() {
    if (!test_path_surface_paints_one_contour()) {
        tessera::testing::err() << "canvas_path: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "canvas_path: ok\n";
    return 0;
}
