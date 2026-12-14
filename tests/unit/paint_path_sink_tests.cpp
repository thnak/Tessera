// SPDX-License-Identifier: MIT
//
// PaintSink::draw_path (issue #1723): a foreign mode-(a) painter emits one contour as one draw.
// Pins the Batched2DSink contract (texture-cache quad, owner-supplied identity, counted no-ops
// without resources), the recorder round-trip (record -> replay identical, segments owned), and
// the ClippedPaintSink forward. Null RHI + fake texture device; no GPU, no wall clock.

#include "path_texture_cache_test_fakes.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/path/path_texture_cache.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/clipped_paint_sink.hpp"
#include "tessera/ui/paint/paint_cache.hpp"
#include "tessera/ui/paint/path_draw.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace {

namespace path = tessera::rendering::path;

using tessera::rendering::gpu::Batched2DRenderer;
using tessera::rendering::null::create_null_device;
using tessera::rendering::null::NullCommandList;
using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::test::path_texture::FakeDevice;
using tessera::ui::paint::Batched2DSink;
using tessera::ui::paint::ClippedPaintSink;
using tessera::ui::paint::PaintCache;
using tessera::ui::paint::PaintRecord;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::PathDraw;

[[nodiscard]] bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_path_sink: " << message << "\n";
    }
    return condition;
}

struct NullRenderer {
    std::unique_ptr<tessera::rendering::rhi::Device> device;
    std::unique_ptr<tessera::rendering::rhi::RenderTarget> target;
    std::unique_ptr<tessera::rendering::rhi::Texture> white;
    std::unique_ptr<tessera::rendering::rhi::Pipeline> pipeline;
    std::unique_ptr<tessera::rendering::rhi::CommandList> commands;
    std::unique_ptr<Batched2DRenderer> renderer;

    NullRenderer() {
        device = create_null_device({});
        target = device->create_render_target(tessera::rendering::rhi::RenderTargetDesc{{64, 64}});
        white = device->create_texture(tessera::rendering::rhi::TextureDesc{{1, 1}});
        pipeline = device->create_pipeline(tessera::rendering::rhi::PipelineDesc{});
        commands = device->create_command_list();
        renderer = std::make_unique<Batched2DRenderer>(*device, *pipeline, *white);
        renderer->begin(*commands, *target, tessera::rendering::rhi::RenderTargetDesc{{64, 64}});
    }

    void finish() {
        renderer->end();
        commands->submit();
    }
};

// One closed triangle contour in absolute paint coordinates, offset from the origin so the
// rect-origin translation is exercised.
std::vector<path::PathSegment> triangle_segments() {
    using path::PointF;
    using path::SegmentKind;
    return {
        {SegmentKind::move_to, {10.0f, 12.0f}, {}, {}},
        {SegmentKind::line_to, {30.0f, 12.0f}, {}, {}},
        {SegmentKind::line_to, {20.0f, 28.0f}, {}, {}},
        {SegmentKind::close, {}, {}, {}},
    };
}

PathDraw triangle_draw(std::span<const path::PathSegment> segments) {
    PathDraw draw;
    draw.rect = Rect{10.0f, 12.0f, 20.0f, 16.0f};
    draw.segments = segments;
    draw.fill = Color{0.2f, 0.4f, 0.8f, 1.0f};
    draw.path_id = 77;
    draw.path_version = 3;
    return draw;
}

bool no_resources_is_counted_noop() {
    NullRenderer harness;
    Batched2DSink sink(*harness.renderer);
    const std::vector<path::PathSegment> segments = triangle_segments();
    sink.draw_path(triangle_draw(segments));
    harness.finish();
    const auto* commands = dynamic_cast<NullCommandList*>(harness.commands.get());
    return expect(!sink.supports_path(), "no texture cache: supports_path is false") &&
           expect(sink.path_stats().missing_resources == 1 && sink.path_stats().draws == 0,
                  "no resources counts a documented no-op") &&
           expect(commands != nullptr && commands->stats().draws == 0,
                  "a resource-less sink emits no draw");
}

bool draws_one_quad_through_the_cache() {
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::null_backend);
    if (!expect(rasterizer != nullptr, "null rasterizer backend is always available")) {
        return false;
    }
    FakeDevice device;
    path::PathTextureCache textures(device, *rasterizer, {});
    NullRenderer harness;
    tessera::ui::paint::VectorPaintConfig config;
    config.textures = &textures;
    Batched2DSink sink(*harness.renderer, nullptr, nullptr, config);
    const std::vector<path::PathSegment> segments = triangle_segments();
    sink.draw_path(triangle_draw(segments));
    bool ok = expect(sink.supports_path(), "with a texture cache supports_path is true") &&
              expect(sink.path_stats().draws == 1 && textures.stats().uploads == 1,
                     "one path draw uploads one texture and issues one quad");
    // Same identity + version: a cache hit, no second upload.
    sink.draw_path(triangle_draw(segments));
    ok = expect(sink.path_stats().draws == 2 && textures.stats().uploads == 1 &&
                    textures.stats().hits == 1,
                "the same path_id/version reuses the cached texture") &&
         ok;
    // A version bump is a new raster (the owner owns geometry identity).
    PathDraw bumped = triangle_draw(segments);
    bumped.path_version = 4;
    sink.draw_path(bumped);
    ok = expect(textures.stats().uploads == 2, "a version bump rasterizes anew") && ok;
    harness.finish();
    const auto* commands = dynamic_cast<NullCommandList*>(harness.commands.get());
    ok = expect(commands != nullptr && commands->stats().draws >= 1,
                "the issued quads reach the (null) command list") &&
         ok;
    return ok;
}

bool invalid_geometry_is_counted_noop() {
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::null_backend);
    FakeDevice device;
    path::PathTextureCache textures(device, *rasterizer, {});
    NullRenderer harness;
    tessera::ui::paint::VectorPaintConfig config;
    config.textures = &textures;
    Batched2DSink sink(*harness.renderer, nullptr, nullptr, config);
    // A drawing command before any move_to is malformed for every backend.
    const std::vector<path::PathSegment> bad = {
        {path::SegmentKind::line_to, {5.0f, 5.0f}, {}, {}},
    };
    PathDraw draw;
    draw.rect = Rect{0.0f, 0.0f, 8.0f, 8.0f};
    draw.segments = bad;
    draw.fill = Color{1.0f, 0.0f, 0.0f, 1.0f};
    draw.path_id = 5;
    draw.path_version = 1;
    sink.draw_path(draw);
    harness.finish();
    return expect(sink.path_stats().failed == 1 && sink.path_stats().draws == 0,
                  "malformed geometry is a counted no-op");
}

class PathCountingSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const Color&) override {}
    void fill_rounded_rect(const Rect&, const Color&, float) override {}
    [[nodiscard]] bool supports_path() const override {
        return true;
    }
    void draw_path(const PathDraw& draw) override {
        ++draws;
        last_rect = draw.rect;
        last_segments = draw.segments.size();
        last_fill = draw.fill;
        last_stroke_width = draw.stroke_width;
        last_path_id = draw.path_id;
    }

    std::uint32_t draws = 0;
    Rect last_rect{};
    std::size_t last_segments = 0;
    std::optional<Color> last_fill;
    float last_stroke_width = 0.0f;
    std::uint64_t last_path_id = 0;
};

bool recorder_round_trips_segments() {
    PathCountingSink target;
    PaintCache::Recorder recorder(target);
    const std::vector<path::PathSegment> segments = triangle_segments();
    PathDraw draw = triangle_draw(segments);
    draw.stroke_color = Color{1.0f, 1.0f, 1.0f, 1.0f};
    draw.stroke_width = 2.0f;
    recorder.draw_path(draw);
    const PaintRecord record = recorder.finish();

    PathCountingSink replayed;
    tessera::ui::paint::replay_paint_ops(record.ops, record.gradients(), record.shape_clips(),
                                         record.paths(), replayed);
    return expect(replayed.draws == 1, "the recorded path replays once") &&
           expect(replayed.last_segments == segments.size(),
                  "replay carries the owned segment list") &&
           expect(replayed.last_rect.x == draw.rect.x && replayed.last_rect.y == draw.rect.y &&
                      replayed.last_rect.width == draw.rect.width &&
                      replayed.last_rect.height == draw.rect.height,
                  "replay carries the draw rect verbatim") &&
           expect(replayed.last_fill.has_value() && replayed.last_stroke_width == 2.0f &&
                      replayed.last_path_id == 77,
                  "replay carries fill, stroke and identity verbatim");
}

bool clipped_sink_forwards_path() {
    PathCountingSink target;
    const std::vector<tessera::rendering::rhi::Scissor> regions = {
        tessera::rendering::rhi::Scissor{0, 0, 64, 64},
    };
    ClippedPaintSink clipped(target, regions);
    const std::vector<path::PathSegment> segments = triangle_segments();
    PathDraw draw = triangle_draw(segments);
    bool ok = expect(clipped.supports_path(), "the clipped sink forwards path support");
    clipped.draw_path(draw);
    ok = expect(target.draws == 1 && target.last_segments == segments.size(),
                "the clipped sink replays the path whole under the damage clip") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = no_resources_is_counted_noop();
    ok = draws_one_quad_through_the_cache() && ok;
    ok = invalid_geometry_is_counted_noop() && ok;
    ok = recorder_round_trips_segments() && ok;
    ok = clipped_sink_forwards_path() && ok;
    if (!ok) {
        tessera::testing::err() << "paint_path_sink: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "paint_path_sink: ok\n";
    return 0;
}
