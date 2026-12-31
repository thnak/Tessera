// SPDX-License-Identifier: MIT

#include "scene_frame_painter.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scale/render_target_extent.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <cstddef>
#include <exception>
#include <string>

namespace tessera::compiler::codegen::cli {
namespace {

namespace gpu = tessera::rendering::gpu;
namespace paint = tessera::ui::paint;

// Counting wrapper around the batched 2D sink: forwards every command that sink can express and
// counts the ones this preview has no input for. It wraps rather than replaces the sink, so the
// pixels come from the same `Batched2DSink` the native window driver and the golden harness use.
//
// The skipped kinds are each a missing *input*, not a missing capability (see the header): no
// AssetBundle for vectors and images, and - for text - no font, which is a property of this frame
// rather than of the preview: when the caller supplied a `PreviewTextStack` the run is forwarded to
// the real sink, which shapes and draws it through the production `TextRenderer`. Counting the
// remainder is what keeps "the canvas is empty" attributable.
class CountingSink final : public paint::PaintSink {
public:
    CountingSink(paint::PaintSink& inner, SceneFrameResult& stats, bool has_text)
        : inner_(&inner),
          stats_(&stats),
          has_text_(has_text) {}

    void fill_rect(const rhi::Rect& rect, const rhi::Color& color) override {
        ++stats_->backgrounds;
        inner_->fill_rect(rect, color);
    }

    void fill_rounded_rect(const rhi::Rect& rect, const rhi::Color& color, float radius) override {
        ++stats_->backgrounds;
        inner_->fill_rounded_rect(rect, color, radius);
    }

    void fill_linear_gradient(const paint::GradientDraw& draw) override {
        inner_->fill_linear_gradient(draw);
    }
    void push_clip(const paint::RoundedClip& clip) override {
        inner_->push_clip(clip);
    }
    void pop_clip() override {
        inner_->pop_clip();
    }
    [[nodiscard]] bool supports_shape_clip() const override {
        return inner_->supports_shape_clip();
    }
    void push_shape_clip(const paint::ShapeClipDraw& clip) override {
        inner_->push_shape_clip(clip);
    }
    [[nodiscard]] bool supports_transform() const override {
        return inner_->supports_transform();
    }
    void push_transform(const rhi::Mat3& transform) override {
        inner_->push_transform(transform);
    }
    void pop_transform() override {
        inner_->pop_transform();
    }

    // With a font the run goes to the nested sink, which shapes it with `HarfBuzzShaper` and draws
    // it through `TextRenderer`'s bounded atlas - the production path, not a preview-only one.
    // Without one, the node's box was already painted and the run is counted.
    void draw_text(const paint::TextDraw& run) override {
        if (has_text_) {
            inner_->draw_text(run);
            return;
        }
        ++stats_->text_skipped;
    }
    void draw_vector(const paint::VectorDraw&) override {
        ++stats_->vectors_skipped;
    }
    void draw_image(const paint::ImageDraw&) override {
        ++stats_->images_skipped;
    }
    [[nodiscard]] bool supports_backdrop() const override {
        return inner_->supports_backdrop();
    }
    void draw_backdrop(const paint::BackdropDraw& draw) override {
        if (!inner_->supports_backdrop()) {
            ++stats_->backdrops_skipped;
            return;
        }
        inner_->draw_backdrop(draw);
    }

private:
    paint::PaintSink* inner_ = nullptr;
    SceneFrameResult* stats_ = nullptr;
    // A property of the frame, not of the sink: whether this call was given a font to draw with.
    bool has_text_ = false;
};

} // namespace

SceneFramePainter::SceneFramePainter(rhi::Device& device, std::uint32_t frames_in_flight)
    : device_(device),
      frames_in_flight_(frames_in_flight == 0 ? 1 : frames_in_flight) {}

SceneFramePainter::~SceneFramePainter() = default;

bool SceneFramePainter::prepare(const rhi::RenderTargetDesc& desc,
                                const rhi::PipelineDesc& pipeline) {
    if (samples_ == desc.sample_count && format_ == desc.format) {
        return true;
    }
    samples_ = 0;
    renderer_.reset();
    // A pipeline is created for the target's format and sample count: a mismatch is a pipeline the
    // renderer refuses anyway, so it is settled here while the description is in hand.
    rhi::PipelineDesc effective = pipeline;
    if (effective.vertex_layout.stride == 0) {
        effective = scene_frame_pipeline_desc(desc.format, desc.sample_count);
    }
    pipeline_ = device_.create_pipeline(effective);
    // Opaque white: the batched renderer's "this draw samples no texture" fill.
    const std::uint32_t white_pixel = 0xFFFFFFFFu;
    rhi::TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    white_desc.pixels = &white_pixel;
    white_desc.row_pitch = 4;
    white_ = device_.create_texture(white_desc);
    if (pipeline_ == nullptr || white_ == nullptr) {
        return false;
    }
    // AA off and golden mode: hard edges and exact bytes, the configuration the cross-backend
    // parity harness renders its reference with (tests/gpu/backends/parity_render.cpp). A preview
    // that antialiased differently from the reference would fail the tolerance for a reason that is
    // not a regression.
    gpu::Batched2DConfig config{4096, false, true};
    config.sample_count = desc.sample_count;
    config.frames_in_flight = frames_in_flight_;
    renderer_ = std::make_unique<gpu::Batched2DRenderer>(device_, *pipeline_, *white_, config);
    format_ = desc.format;
    samples_ = desc.sample_count;
    return true;
}

SceneFrameResult SceneFramePainter::record(rhi::CommandList& commands, const ui::Node& root,
                                           const ui::style::CompiledStyleSheet& sheet,
                                           const rhi::RenderTarget& target,
                                           const rhi::RenderTargetDesc& desc,
                                           const rhi::PipelineDesc& pipeline,
                                           PreviewTextStack* text, float device_scale,
                                           const paint::PaintView* view) {
    SceneFrameResult result;
    // The device scale is the frame's, not the layout's (issue #599): the tree is laid out in CSS
    // px and the target is the device-pixel grid, so a DPR-2 canvas needs every position doubled or
    // the scene paints into the top-left quarter of its surface. `content_scale_for` is what the
    // app's frame uses, so a bad scale degrades to 1 instead of collapsing or mirroring the frame.
    const ui::scale::ContentScale scale = ui::scale::content_scale_for(device_scale);
    if (!prepare(desc, pipeline)) {
        result.error = "scene_frame_paint: the device could not create the frame's objects";
        return result;
    }
    try {
        // Style must come from the sheet the layout resolved against, or a painted node could have
        // a different size than the box it was laid out in.
        ui::style::SceneStyleTree style_tree(root);
        // `font-size` in viewport units: the root's laid-out box is the simulated window.
        if (root.bounds().width > 0.0f) {
            style_tree.set_viewport(root.bounds().width, root.bounds().height);
        }
        paint::SceneStyleProvider styles(sheet, style_tree);
        // The font, when the caller has one: the production shaper and atlas renderer, borrowed for
        // the duration of the frame. Without it the sink draws boxes only and every run is counted,
        // which is the documented degraded state.
        paint::Batched2DSink batched(*renderer_, text != nullptr ? &text->renderer() : nullptr,
                                     text != nullptr ? &text->shaper() : nullptr);
        CountingSink sink(batched, result, text != nullptr);

        renderer_->begin(commands, target, desc);
        // **The device scale is the frame's, not the layout's** (issue #599): the tree is laid out
        // in CSS px and the target is the device-pixel grid, so the paint side has to compose the
        // two, exactly as the app's frame does (`apply_frame_transform`, src/app/window_aa.cpp).
        // The preview used to skip this, so a DPR-2 canvas painted the scene 1:1 into the top-left
        // quarter of its surface. At 1.0 the renderer's begin() already left the transform at
        // identity, so the ordinary path records the same commands it always did.
        // At 1.0 the renderer's begin() already left the transform at identity, and setting it
        // would record no different commands; skipping the call keeps the ordinary path byte-
        // identical to every frame recorded before this was applied.
        if (!scale.is_identity()) {
            renderer_->set_content_scale(scale.x, scale.y);
        }
        if (text != nullptr) {
            // Once per frame, before any draw: the atlas pins the pages this frame references so a
            // genuine overflow is reported as a drop instead of silently evicting ink mid-frame.
            batched.begin_text_frame();
        }
        // The font-free path measures text with the deterministic stub, exactly as it always has; a
        // real face measures through the paint metrics source the stack exposes, so a wrapped
        // line's box matches the advances the shaper will produce.
        paint::PaintContext context;
        if (text != nullptr) {
            context.text_metrics_source = &text->paint_metrics();
        }
        // Border snapping and the vector raster extent follow the same scale the geometry does, so
        // the three cannot disagree about the device (src/app/window_frame.cpp sets the pair
        // together for the same reason).
        context.device_scale = scale.x;
        batched.set_vector_device_scale(scale.x);
        // The app's page colour fills the whole frame, as a browser's root background fills the
        // canvas.
        context.canvas = paint::canvas_background(root, styles);
        context.view = view;
        const paint::PaintStats painted = paint::paint_scene(root, styles, sink, context);
        renderer_->end();
        result.nodes = painted.nodes;
        result.borders = painted.borders;
        result.texts = painted.texts;
        result.draw_calls = renderer_->draw_calls();
        result.vertex_count = renderer_->vertex_count();
        if (text != nullptr) {
            // Sampled after the frame: the atlas's drop counter is cumulative, and this frame is
            // the one whose draws could have added to it.
            result.glyphs_dropped = static_cast<std::size_t>(text->counters().glyphs_dropped);
        }
    } catch (const std::exception& failure) {
        result.error = std::string("scene_frame_paint: ") + failure.what();
    }
    return result;
}

} // namespace tessera::compiler::codegen::cli
