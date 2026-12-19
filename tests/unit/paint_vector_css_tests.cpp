// SPDX-License-Identifier: MIT
//
// CSS SVG paint on `Path` nodes (issue #1883 slice 6): the stylesheet rule flows into VectorDraw,
// the paint cache records/replays the override fields verbatim, `Batched2DSink` derives the shape
// paint under an override-distinct texture key, and the no-override path keeps the legacy document
// key and shape paint unchanged. Deterministic: fake texture device, null RHI, no wall clock.

#include "path_texture_cache_test_fakes.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/path/path_texture_cache.hpp"
#include "tessera/rendering/path/svg_document_cache.hpp"
#include "tessera/rendering/path/svg_loader.hpp"
#include "tessera/rendering/path/svg_texture.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/assets/asset_svg.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/clipped_paint_sink.hpp"
#include "tessera/ui/paint/paint_cache.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/vector_paint_override.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace assets = tessera::ui::assets;
namespace path = tessera::rendering::path;

using tessera::rendering::gpu::Batched2DRenderer;
using tessera::rendering::null::create_null_device;
using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::test::path_texture::fake_texture;
using tessera::test::path_texture::FakeDevice;
using tessera::test::path_texture::FakeTexture;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;
using tessera::ui::paint::Batched2DSink;
using tessera::ui::paint::ClippedPaintSink;
using tessera::ui::paint::paint_scene;
using tessera::ui::paint::PaintCache;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::PaintStats;
using tessera::ui::paint::StyleProvider;
using tessera::ui::paint::VectorDraw;
using tessera::ui::paint::VectorPaintOverride;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::StyleNode;
using Rgba8 = tessera::rendering::path::Rgba8;

[[nodiscard]] bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_vector_css: " << message << "\n";
    }
    return condition;
}

[[nodiscard]] bool same_rgba(const Rgba8& a, const Rgba8& b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

[[nodiscard]] VectorDraw sample_draw(std::string_view asset, Rect rect) {
    VectorDraw draw;
    draw.asset = asset;
    draw.rect = rect;
    draw.tint = Color{1.0f, 1.0f, 1.0f, 1.0f};
    return draw;
}

path::PathShape sample_shape(Rgba8 fill, std::optional<path::StrokeStyle> stroke) {
    path::Path path;
    path.segments.push_back({path::SegmentKind::move_to, {1.0f, 1.0f}, {}, {}});
    path.segments.push_back({path::SegmentKind::line_to, {7.0f, 1.0f}, {}, {}});
    path.segments.push_back({path::SegmentKind::close, {}, {}, {}});
    path::PaintStyle paint;
    paint.fill = fill;
    paint.stroke = stroke;
    return path::PathShape{std::move(path), paint};
}

path::SvgDocument sample_document() {
    path::StrokeStyle stroke;
    stroke.color = Rgba8{40, 50, 60, 255};
    stroke.width = 4.0f;
    stroke.cap = path::LineCap::butt;
    path::SvgDocument document;
    document.width = 8;
    document.height = 8;
    document.shapes.push_back(sample_shape(Rgba8{10, 20, 30, 255}, stroke));
    document.shapes.push_back(sample_shape(Rgba8{1, 2, 3, 255}, std::nullopt));
    return document;
}

bool apply_overrides_semantics() {
    const path::SvgDocument source = sample_document();
    VectorDraw draw = sample_draw("icon.svg", Rect{0.0f, 0.0f, 8.0f, 8.0f});
    draw.fill = VectorPaintOverride::color;
    draw.fill_color = Rgba8{200, 0, 0, 255};
    draw.stroke = VectorPaintOverride::color;
    draw.stroke_color = Rgba8{0, 200, 0, 255};
    draw.stroke_width = 2.0f;
    draw.stroke_cap = path::LineCap::round;

    const path::SvgDocument derived =
        tessera::ui::paint::apply_vector_paint_overrides(source, draw);
    bool ok = expect(derived.shapes.size() == 2, "every decoded shape keeps its entry") &&
              expect(derived.shapes[0].paint.fill.has_value() &&
                         same_rgba(*derived.shapes[0].paint.fill, draw.fill_color),
                     "a CSS fill color replaces the SVG fill") &&
              expect(derived.shapes[0].paint.stroke.has_value() &&
                         same_rgba(derived.shapes[0].paint.stroke->color, draw.stroke_color) &&
                         derived.shapes[0].paint.stroke->width == 2.0f &&
                         derived.shapes[0].paint.stroke->cap == path::LineCap::round,
                     "a CSS stroke color/width/cap replaces the SVG stroke") &&
              expect(derived.shapes[1].paint.stroke.has_value() &&
                         same_rgba(derived.shapes[1].paint.stroke->color, draw.stroke_color) &&
                         derived.shapes[1].paint.stroke->width == 2.0f &&
                         derived.shapes[1].paint.stroke->cap == path::LineCap::round,
                     "a CSS stroke creates the missing stroke with default join/miter") &&
              expect(same_rgba(*source.shapes[0].paint.fill, Rgba8{10, 20, 30, 255}),
                     "the source document is not mutated");

    VectorDraw none = sample_draw("icon.svg", Rect{0.0f, 0.0f, 8.0f, 8.0f});
    none.fill = VectorPaintOverride::none;
    none.stroke = VectorPaintOverride::none;
    const path::SvgDocument cleared =
        tessera::ui::paint::apply_vector_paint_overrides(source, none);
    ok = expect(!cleared.shapes[0].paint.fill.has_value() &&
                    !cleared.shapes[0].paint.stroke.has_value() &&
                    !cleared.shapes[1].paint.fill.has_value(),
                "fill/stroke none clears the SVG paint") &&
         ok;

    VectorDraw zero_width = sample_draw("icon.svg", Rect{0.0f, 0.0f, 8.0f, 8.0f});
    zero_width.stroke_width = 0.0f;
    const path::SvgDocument hidden =
        tessera::ui::paint::apply_vector_paint_overrides(source, zero_width);
    ok = expect(!hidden.shapes[0].paint.stroke.has_value() &&
                    hidden.shapes[0].paint.fill.has_value(),
                "stroke-width 0 removes the existing stroke and keeps the fill") &&
         ok;

    VectorDraw width_only = sample_draw("icon.svg", Rect{0.0f, 0.0f, 8.0f, 8.0f});
    width_only.stroke_width = 7.0f;
    const path::SvgDocument widened =
        tessera::ui::paint::apply_vector_paint_overrides(source, width_only);
    ok = expect(widened.shapes[0].paint.stroke.has_value() &&
                    widened.shapes[0].paint.stroke->width == 7.0f &&
                    same_rgba(widened.shapes[0].paint.stroke->color, Rgba8{40, 50, 60, 255}),
                "stroke-width updates an existing stroke colour") &&
         expect(!widened.shapes[1].paint.stroke.has_value(),
                "stroke-width alone does not create a stroke without a colour") &&
         ok;

    VectorDraw stroke_color = sample_draw("icon.svg", Rect{0.0f, 0.0f, 8.0f, 8.0f});
    stroke_color.stroke = VectorPaintOverride::color;
    stroke_color.stroke_color = Rgba8{1, 2, 3, 255};
    const path::SvgDocument stroked =
        tessera::ui::paint::apply_vector_paint_overrides(source, stroke_color);
    ok = expect(stroked.shapes[0].paint.stroke.has_value() &&
                    stroked.shapes[0].paint.stroke->width == 4.0f,
                "stroke colour keeps an existing SVG width") &&
         expect(stroked.shapes[1].paint.stroke.has_value() &&
                    stroked.shapes[1].paint.stroke->width == 1.0f &&
                    stroked.shapes[1].paint.stroke->cap == path::LineCap::butt,
                "a new CSS stroke defaults to width 1 and butt cap") &&
         ok;

    // CurrentColor baking: the Path`tint_current_color` white document with a CSS override keeps
    // the currentColor channel (baked) and the override channel exact.
    path::SvgDocument white_doc;
    white_doc.width = 8;
    white_doc.height = 8;
    path::StrokeStyle white_stroke;
    white_stroke.color = Rgba8{255, 255, 255, 200};
    white_stroke.width = 3.0f;
    white_doc.shapes.push_back(sample_shape(Rgba8{255, 255, 255, 255}, white_stroke));
    white_doc.shapes.push_back(sample_shape(Rgba8{255, 255, 255, 255}, std::nullopt));
    VectorDraw tinted = sample_draw("icon.svg", Rect{0.0f, 0.0f, 8.0f, 8.0f});
    tinted.current_color = Rgba8{16, 32, 48, 128};
    tinted.fill = VectorPaintOverride::color;
    tinted.fill_color = Rgba8{200, 0, 0, 255};
    const path::SvgDocument baked =
        tessera::ui::paint::apply_vector_paint_overrides(white_doc, tinted);
    ok = expect(baked.shapes[0].paint.fill.has_value() &&
                    same_rgba(*baked.shapes[0].paint.fill, Rgba8{200, 0, 0, 255}),
                "an override fill beats the baked currentColor") &&
         expect(baked.shapes[0].paint.stroke.has_value() &&
                    same_rgba(baked.shapes[0].paint.stroke->color, Rgba8{16, 32, 48, 100}),
                "the untouched white stroke bakes the node color and its alpha") &&
         expect(!baked.shapes[1].paint.stroke.has_value(),
                "a fill override does not synthesize a stroke on a shape without one") &&
         ok;
    return ok;
}

bool override_identity_is_distinct() {
    VectorDraw first = sample_draw("icon.svg", Rect{0.0f, 0.0f, 8.0f, 8.0f});
    first.fill = VectorPaintOverride::color;
    first.fill_color = Rgba8{255, 0, 0, 255};
    VectorDraw second = first;
    second.fill_color = Rgba8{0, 255, 0, 255};
    VectorDraw third = first;
    third.stroke_width = 1.5f;
    const path::SvgDocument document = sample_document();
    const path::SvgTextureKey legacy = path::make_svg_texture_key(0x1234ULL, 0, document, 1000);
    const path::SvgTextureKey key1 =
        tessera::ui::paint::make_vector_override_texture_key(0x1234ULL, first, document, 1000);
    const path::SvgTextureKey key2 =
        tessera::ui::paint::make_vector_override_texture_key(0x1234ULL, second, document, 1000);
    const path::SvgTextureKey key3 =
        tessera::ui::paint::make_vector_override_texture_key(0x1234ULL, third, document, 1000);
    return expect(tessera::ui::paint::vector_paint_override_hash(first) !=
                      tessera::ui::paint::vector_paint_override_hash(second),
                  "different override colors hash differently") &&
           expect(key1 != key2 && key1 != key3 && key2 != key3,
                  "distinct overrides produce distinct texture keys") &&
           expect(key1.document_id != legacy.document_id || key1.document_version != 0,
                  "an overridden key differs from the legacy document key") &&
           expect(key1.width == 8 && key1.height == 8 && key1.scale_milli == 1000,
                  "the key keeps the document extent and scale");
}

struct StubStyles final : public StyleProvider {
    void set(NodeId id, ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    [[nodiscard]] ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? ComputedStyle{} : found->second;
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
};

class RecordingSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const Color&) override {}
    void fill_rounded_rect(const Rect&, const Color&, float) override {}
    void draw_vector(const VectorDraw& draw) override {
        draws.push_back(draw);
    }

    std::vector<VectorDraw> draws;
};

bool style_paint_pass_and_cache_replay() {
    const tessera::ui::style::CompiledStyleSheet sheet = tessera::ui::style::compile_stylesheet(
        ".path { color: #102030; fill: #ff0000; stroke: currentColor; "
        "stroke-width: 2.5; stroke-linecap: square; }\n"
        ".plain { fill: none; stroke: none; }\n");
    StyleNode styled_node;
    styled_node.set_tag("path");
    styled_node.set_classes({"path"});
    const ComputedStyle styled = sheet.compute(styled_node, nullptr);

    Node node(1);
    node.set_bounds({0.0f, 0.0f, 32.0f, 32.0f});
    PaintData paint;
    paint.kind = PaintKind::Vector;
    paint.vector_mut().asset = "icon.svg";
    node.set_paint_data(std::move(paint));
    StubStyles styles;
    styles.set(1, styled);

    RecordingSink sink;
    const PaintStats stats = paint_scene(node, styles, sink);
    bool ok = expect(stats.vectors == 1 && sink.draws.size() == 1,
                     "a Path-like node emits one vector draw") &&
              expect(sink.draws[0].fill == VectorPaintOverride::color &&
                         same_rgba(sink.draws[0].fill_color, Rgba8{255, 0, 0, 255}),
                     "the stylesheet fill reaches VectorDraw") &&
              expect(sink.draws[0].stroke == VectorPaintOverride::color &&
                         same_rgba(sink.draws[0].stroke_color, Rgba8{16, 32, 48, 255}),
                     "currentColor resolves against the node color") &&
              expect(sink.draws[0].stroke_width.has_value() &&
                         sink.draws[0].stroke_width.value() == 2.5f &&
                         sink.draws[0].stroke_cap.has_value() &&
                         *sink.draws[0].stroke_cap == path::LineCap::square,
                     "stroke-width and stroke-linecap reach VectorDraw") &&
              expect(!sink.draws[0].current_color.has_value(),
                     "a document with literal SVG paint does not bake currentColor");
    if (!ok) {
        return false;
    }

    // `fill: none` / `stroke: none` stay explicit in VectorDraw (distinct from absent).
    StyleNode plain_node;
    plain_node.set_tag("path");
    plain_node.set_classes({"plain"});
    styles.set(1, sheet.compute(plain_node, nullptr));
    RecordingSink plain_sink;
    paint_scene(node, styles, plain_sink);
    ok = expect(plain_sink.draws.size() == 1 &&
                    plain_sink.draws[0].fill == VectorPaintOverride::none &&
                    plain_sink.draws[0].stroke == VectorPaintOverride::none,
                "fill/stroke none reach VectorDraw as the none state") &&
         ok;

    // Record/replay preserves every override field.
    RecordingSink target;
    {
        PaintCache::Recorder recorder(target);
        recorder.draw_vector(sink.draws[0]);
        const tessera::ui::paint::PaintRecord record = recorder.finish();
        RecordingSink replayed;
        tessera::ui::paint::replay_paint_ops(record.ops, record.gradients(), record.shape_clips(),
                                             record.paths(), replayed);
        if (!expect(replayed.draws.size() == 1, "the recorder replays the vector draw") ||
            !expect(replayed.draws[0].fill == VectorPaintOverride::color &&
                        same_rgba(replayed.draws[0].fill_color, Rgba8{255, 0, 0, 255}) &&
                        replayed.draws[0].stroke == VectorPaintOverride::color &&
                        same_rgba(replayed.draws[0].stroke_color, Rgba8{16, 32, 48, 255}) &&
                        replayed.draws[0].stroke_width == std::optional<float>{2.5f} &&
                        replayed.draws[0].stroke_cap ==
                            std::optional<path::LineCap>{path::LineCap::square},
                    "replay carries every override field verbatim")) {
            return false;
        }
    }
    {
        RecordingSink clipped_target;
        const std::vector<tessera::rendering::rhi::Scissor> regions = {
            tessera::rendering::rhi::Scissor{0, 0, 32, 32}};
        ClippedPaintSink clipped(clipped_target, regions);
        clipped.draw_vector(sink.draws[0]);
        ok = expect(clipped_target.draws.size() == 1 &&
                        clipped_target.draws[0].fill == VectorPaintOverride::color &&
                        clipped_target.draws[0].stroke_width == std::optional<float>{2.5f},
                    "clipped replay forwards the override fields") &&
             ok;
    }
    return ok;
}

} // namespace

int main() {
    bool ok = apply_overrides_semantics();
    ok = override_identity_is_distinct() && ok;
    ok = style_paint_pass_and_cache_replay() && ok;
    if (!ok) {
        tessera::testing::err() << "paint_vector_css: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "paint_vector_css: ok\n";
    return 0;
}
