// SPDX-License-Identifier: MIT
//
// CpuPaintSink::draw_path (issue #1723), the CPU twin of the GPU sink path: a filled contour is
// rasterized through the CPU path rasterizer and blitted into the integer rect; an even-odd hole
// stays empty; a stroke draws its centerline. Pixel checks on the deterministic CpuCanvas;
// skipped when the build has no ThorVG rasterizer (the sink's documented no-op).

#include "cpu_paint_sink.hpp"
#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/software/cpu_canvas.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/path_draw.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace {

namespace path = tessera::rendering::path;

using tessera::poc::batched2d::CpuPaintSink;
using tessera::poc::batched2d::CpuVectorConfig;
using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::rendering::software::CpuCanvas;
using tessera::ui::paint::PathDraw;

[[nodiscard]] bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_path_cpu: " << message << "\n";
    }
    return condition;
}

[[nodiscard]] bool pixel_is(const CpuCanvas& canvas, std::uint32_t x, std::uint32_t y, Color want,
                            int tolerance = 2) {
    const std::size_t at = (static_cast<std::size_t>(y) * canvas.width() + x) * 4;
    const std::span<const std::uint8_t> pixels = canvas.pixels();
    const auto near = [tolerance](std::uint8_t have, float want_channel) {
        const int diff = static_cast<int>(have) - static_cast<int>(want_channel * 255.0f + 0.5f);
        return diff >= -tolerance && diff <= tolerance;
    };
    return near(pixels[at], want.r) && near(pixels[at + 1], want.g) &&
           near(pixels[at + 2], want.b) && near(pixels[at + 3], want.a);
}

// A square ring contour: outer square, then the hole square wound the same way, so non-zero
// fills the hole while even-odd leaves it empty.
PathDraw ring_draw(path::FillRule rule) {
    using path::PointF;
    using path::SegmentKind;
    const std::vector<path::PathSegment> segments = {
        {SegmentKind::move_to, {4.0f, 4.0f}, {}, {}},
        {SegmentKind::line_to, {28.0f, 4.0f}, {}, {}},
        {SegmentKind::line_to, {28.0f, 28.0f}, {}, {}},
        {SegmentKind::line_to, {4.0f, 28.0f}, {}, {}},
        {SegmentKind::close, {}, {}, {}},
        {SegmentKind::move_to, {12.0f, 12.0f}, {}, {}},
        {SegmentKind::line_to, {20.0f, 12.0f}, {}, {}},
        {SegmentKind::line_to, {20.0f, 20.0f}, {}, {}},
        {SegmentKind::line_to, {12.0f, 20.0f}, {}, {}},
        {SegmentKind::close, {}, {}, {}},
    };
    // Segments must outlive the draw: the caller owns this storage per draw below via a static
    // thread_local-free approach -- the test keeps its own copies beside each draw.
    static thread_local std::vector<path::PathSegment> storage;
    storage = segments;
    PathDraw draw;
    draw.rect = Rect{4.0f, 4.0f, 24.0f, 24.0f};
    draw.segments = storage;
    draw.fill_rule = rule;
    draw.fill = Color{0.8f, 0.2f, 0.2f, 1.0f};
    draw.path_id = 9;
    draw.path_version = 1;
    return draw;
}

[[nodiscard]] bool fill_rules() {
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (rasterizer == nullptr) {
        tessera::testing::out() << "paint_path_cpu: skipped (no ThorVG rasterizer)\n";
        return true;
    }
    const Color red{0.8f, 0.2f, 0.2f, 1.0f};
    const Color black{0.0f, 0.0f, 0.0f, 1.0f};

    CpuCanvas nonzero(32, 32);
    nonzero.clear(black);
    CpuPaintSink sink_nonzero(nonzero, nullptr, nullptr,
                              CpuVectorConfig{nullptr, nullptr, rasterizer.get(), 1.0f});
    // ring_draw's segments live in its static storage, valid for these draws.
    sink_nonzero.draw_path(ring_draw(path::FillRule::non_zero));
    bool ok = expect(sink_nonzero.path_draws() == 1, "the filled ring drew once") &&
              expect(pixel_is(nonzero, 6, 6, red), "the ring band is filled") &&
              expect(pixel_is(nonzero, 16, 16, red), "non-zero fills the same-wound hole");

    CpuCanvas evenodd(32, 32);
    evenodd.clear(black);
    CpuPaintSink sink_evenodd(evenodd, nullptr, nullptr,
                              CpuVectorConfig{nullptr, nullptr, rasterizer.get(), 1.0f});
    sink_evenodd.draw_path(ring_draw(path::FillRule::even_odd));
    ok = expect(pixel_is(evenodd, 6, 6, red), "the even-odd band is filled") &&
         expect(pixel_is(evenodd, 16, 16, black), "even-odd leaves the hole empty") && ok;
    return ok;
}

bool stroke_centerline() {
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (rasterizer == nullptr) {
        return true; // covered by the skip line in fill_rules
    }
    using path::SegmentKind;
    const std::vector<path::PathSegment> segments = {
        {SegmentKind::move_to, {4.0f, 16.0f}, {}, {}},
        {SegmentKind::line_to, {28.0f, 16.0f}, {}, {}},
    };
    PathDraw draw;
    draw.rect = Rect{4.0f, 12.0f, 24.0f, 8.0f};
    draw.segments = segments;
    draw.stroke_color = Color{0.2f, 0.8f, 0.2f, 1.0f};
    draw.stroke_width = 3.0f;
    draw.stroke_cap = path::LineCap::round;
    draw.path_id = 11;
    draw.path_version = 1;

    CpuCanvas canvas(32, 32);
    canvas.clear(Color{0.0f, 0.0f, 0.0f, 1.0f});
    CpuPaintSink sink(canvas, nullptr, nullptr,
                      CpuVectorConfig{nullptr, nullptr, rasterizer.get(), 1.0f});
    sink.draw_path(draw);
    const Color green{0.2f, 0.8f, 0.2f, 1.0f};
    return expect(sink.path_draws() == 1, "the stroke drew once") &&
           expect(pixel_is(canvas, 16, 16, green), "the stroke covers its centerline") &&
           expect(pixel_is(canvas, 16, 6, Color{0.0f, 0.0f, 0.0f, 1.0f}),
                  "the stroke stays off the rows above its width");
}

bool no_rasterizer_is_noop() {
    using path::SegmentKind;
    const std::vector<path::PathSegment> segments = {
        {SegmentKind::move_to, {4.0f, 4.0f}, {}, {}},
        {SegmentKind::line_to, {12.0f, 4.0f}, {}, {}},
        {SegmentKind::close, {}, {}, {}},
    };
    PathDraw draw;
    draw.rect = Rect{4.0f, 4.0f, 8.0f, 8.0f};
    draw.segments = segments;
    draw.fill = Color{0.8f, 0.2f, 0.2f, 1.0f};

    CpuCanvas canvas(16, 16);
    canvas.clear(Color{0.0f, 0.0f, 0.0f, 1.0f});
    CpuPaintSink sink(canvas);
    sink.draw_path(draw);
    return expect(!sink.supports_path(), "no rasterizer: supports_path is false") &&
           expect(sink.path_draws() == 0, "no rasterizer: nothing is drawn");
}

} // namespace

int main() {
    bool ok = fill_rules();
    ok = stroke_centerline() && ok;
    ok = no_rasterizer_is_noop() && ok;
    if (!ok) {
        tessera::testing::err() << "paint_path_cpu: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "paint_path_cpu: ok\n";
    return 0;
}
