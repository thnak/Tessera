// SPDX-License-Identifier: MIT
//
// Canvas mode (b) (issue #1720, docs/design/canvas-seam.md section 2): the library-owned
// texture composite behind CanvasSurface. Pins the texture-wins precedence (a non-null
// texture replaces draw; a null texture - mode (a) or device loss - falls back to draw),
// the in-slot paint order and overflow clip, opacity folding into the tint alpha, resize
// feedback through on_bounds_changed with stretch at mismatched texel sizes, the #1112
// paint-cache hazard (the recorded borrowed pointer replays verbatim, replace +
// invalidate picks up the new pointer, calls are not re-asked on a hit), device loss
// (null -> nothing -> recreate+invalidate -> composite resumes), the advance/tick swap
// path under a ManualClock, detach/destruction silence, and the supports_texture query.
// Null RHI device textures + a recording sink + ManualClock; no GPU, no wall clock.

#include "paint_cache_test_support.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/canvas/canvas_host.hpp"
#include "tessera/ui/canvas/canvas_surface.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/clipped_paint_sink.hpp"
#include "tessera/ui/paint/paint_cache.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/subtree_paint_cache.hpp"
#include "tessera/ui/scene/node_builder.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace canvas = tessera::ui::canvas;
namespace rhi = tessera::rendering::rhi;
using namespace paint_cache_test;
using tessera::ui::has_flag;
using tessera::ui::paint::Batched2DSink;
using tessera::ui::paint::ClippedPaintSink;

// One letter per bridge emit: F = fill_rect (background/border), T = the texture composite,
// C = a mode-(a) marker rect, so the order is the subject of the test (the canvas_surface
// F/C pin, extended). Clips record their depth at the T, like the overflow-clip check there.
class OrderSink final : public PaintSink {
public:
    void fill_rect(const Rect& rect, const Color& color) override {
        (void)rect;
        order += (color.r > 0.9f && color.g < 0.1f && color.b < 0.1f) ? 'C' : 'F';
        if (order.back() == 'C') {
            clip_depth_at_canvas = clip_depth;
            canvas_rect = rect;
        }
    }
    void fill_rounded_rect(const Rect&, const Color&, float) override {
        order += 'R';
    }
    void push_clip(const RoundedClip& clip) override {
        ++clip_depth;
        last_clip = clip.rect;
    }
    void pop_clip() override {
        --clip_depth;
    }
    void draw_texture(const TextureDraw& draw) override {
        order += 'T';
        clip_depth_at_texture = clip_depth;
        texture_draw = draw;
        texture_draws.push_back(draw);
    }
    [[nodiscard]] bool supports_transform() const override {
        return false; // axis-aligned boxes only; the border box is the sink space
    }

    std::string order;
    int clip_depth = 0;
    int clip_depth_at_canvas = -1;
    int clip_depth_at_texture = -1;
    Rect last_clip{};
    Rect canvas_rect{};
    TextureDraw texture_draw{};
    std::vector<TextureDraw> texture_draws;
};

// A derived mode-(b) surface over the null device: the texture is a real null-backend
// Texture owned by the fake library, swapped/recreated explicitly by the test. Records
// every host observation so the resize/loss rules are assertable.
class TextureSurface final : public canvas::CanvasSurface {
public:
    explicit TextureSurface(rhi::Texture* texture)
        : texture_(texture) {}

    canvas::CanvasTextureFrame
    texture_frame(const canvas::CanvasDrawContext& context) const override {
        ++texture_calls;
        last_context = context;
        canvas::CanvasTextureFrame frame;
        frame.texture = texture_;
        frame.uv = uv_;
        frame.texel_width = texel_width_;
        frame.texel_height = texel_height_;
        return frame;
    }

    void draw(tessera::ui::paint::PaintSink& sink,
              const canvas::CanvasDrawContext& context) const override {
        ++draw_calls;
        sink.fill_rect(context.bounds, Color{1.0f, 0.0f, 0.0f, 1.0f}); // the mode-(a) 'C' marker
    }

    void on_bounds_changed(const canvas::CanvasDrawContext& context) override {
        ++bounds_calls;
        last_bounds = context.bounds;
        last_bounds_opacity = context.opacity;
    }

    bool advance(double) override {
        // The off-frame render: swap to the prepared texture, then report settled. The
        // host damages the node when this returns true (the tick path re-queries).
        if (pending_texture_ != nullptr) {
            texture_ = pending_texture_;
            pending_texture_ = nullptr;
            return true;
        }
        return false;
    }

    void simulate_loss() {
        texture_ = nullptr; // the device took the texture; the next paint sees null
    }
    void recreate(rhi::Texture* fresh) {
        texture_ = fresh; // the library rebuilt on the new device; invalidate resumes us
    }
    void prepare_swap(rhi::Texture* next) {
        pending_texture_ = next;
    }
    void set_uv(rhi::Rect uv) {
        uv_ = uv;
    }
    void set_texels(float w, float h) {
        texel_width_ = w;
        texel_height_ = h;
    }
    [[nodiscard]] rhi::Texture* current() const {
        return texture_;
    }

    mutable int texture_calls = 0;
    mutable int draw_calls = 0;
    int bounds_calls = 0;
    mutable canvas::CanvasDrawContext last_context{};
    Rect last_bounds{};
    float last_bounds_opacity = -1.0f;

private:
    rhi::Texture* texture_ = nullptr;
    rhi::Texture* pending_texture_ = nullptr;
    rhi::Rect uv_{0.0f, 0.0f, 1.0f, 1.0f};
    float texel_width_ = 0.0f;
    float texel_height_ = 0.0f;
};

struct Scene {
    Node root{1};
    Node* canvas_node = nullptr;
    Node* cover = nullptr;
    CountingStyles styles;
    canvas::CanvasHost host;

    Scene() {
        root.set_bounds({0, 0, 200, 100});
        canvas_node = &root.add_child(std::make_unique<Node>(2));
        canvas_node->set_element_kind(tessera::ui::ElementKind::Canvas);
        canvas_node->set_bounds({10, 10, 64, 32});
        cover = &root.add_child(std::make_unique<Node>(3));
        cover->set_bounds({40, 10, 64, 32});
        styles.set(1, styled({{"background-color", "#101010"}}));
        styles.set(2, styled({{"background-color", "#202020"},
                              {"overflow-x", "hidden"},
                              {"overflow-y", "hidden"}}));
        styles.set(3, styled({{"background-color", "#00ff00"}}));
    }

    void settle() {
        clear_all(root);
    }
};

PaintContext hooked(Scene& s) {
    PaintContext context;
    context.node_hook = &s.host;
    return context;
}

std::string paint(Scene& s, OrderSink& sink) {
    (void)paint_scene(s.root, s.styles, sink, hooked(s));
    return sink.order;
}

bool near(double a, double b) {
    return std::fabs(a - b) < 1e-9;
}

bool nearf(float a, float b) {
    return std::fabs(a - b) < 1e-6f;
}

class Fixture {
public:
    Fixture() {
        device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
        tex_a = device->create_texture(rhi::TextureDesc{{64, 32}});
        tex_b = device->create_texture(rhi::TextureDesc{{128, 64}});
    }

    std::unique_ptr<rhi::Device> device;
    std::unique_ptr<rhi::Texture> tex_a;
    std::unique_ptr<rhi::Texture> tex_b;
};

// Mode (b) happy path: one texture composite in the node's slot (F background, T texture,
// F covering sibling), inside the overflow clip, the quad exactly the border box with the
// frame's uv, tint alpha folding context.opacity, and draw() never called (texture wins).
bool test_texture_composite_wins() {
    Fixture fx;
    Scene s;
    TextureSurface surface(fx.tex_a.get());
    surface.set_uv({0.25f, 0.0f, 0.5f, 1.0f});
    surface.set_texels(64.0f, 32.0f);
    (void)s.host.register_surface(surface, *s.canvas_node);
    s.settle();

    OrderSink sink;
    const std::string order = paint(s, sink);
    bool ok = expect(order == "FFTF", "the texture composites in the node's paint slot");
    ok =
        expect(sink.clip_depth_at_texture == 1, "the texture draws inside the overflow clip") && ok;
    ok = expect(sink.last_clip.x == 10.0f && sink.last_clip.y == 10.0f &&
                    sink.last_clip.width == 64.0f && sink.last_clip.height == 32.0f,
                "the clip is the canvas border box") &&
         ok;
    const TextureDraw& draw = sink.texture_draw;
    ok = expect(draw.texture == fx.tex_a.get(), "the quad samples the library texture") && ok;
    ok = expect(draw.rect.x == 10.0f && draw.rect.y == 10.0f && draw.rect.width == 64.0f &&
                    draw.rect.height == 32.0f,
                "the quad is exactly the border box in sink space") &&
         ok;
    ok = expect(nearf(draw.uv.x, 0.25f) && nearf(draw.uv.y, 0.0f) && nearf(draw.uv.width, 0.5f) &&
                    nearf(draw.uv.height, 1.0f),
                "the quad carries the frame uv verbatim") &&
         ok;
    ok = expect(nearf(draw.tint.a, 1.0f) && nearf(draw.tint.r, 1.0f),
                "tint is white with opacity folded into alpha") &&
         ok;
    ok = expect(surface.draw_calls == 0, "texture wins: draw never runs while a texture is up") &&
         ok;
    ok = expect(surface.stats().paints == 1, "a texture composite counts as a paint") && ok;
    ok = expect(sink.texture_draws.size() == 1, "exactly one texture quad was emitted") && ok;
    ok = expect(surface.bounds_calls == 1, "the first paint fires resize feedback") && ok;
    return ok;
}

// Opacity: host opacity and node opacity both compound into the tint alpha (the context
// opacity), and a fully transparent surface emits nothing at all.
bool test_opacity_folds_into_tint() {
    Fixture fx;
    Scene s;
    TextureSurface surface(fx.tex_a.get());
    (void)s.host.register_surface(surface, *s.canvas_node, 0.5f);
    s.settle();

    OrderSink sink;
    (void)paint(s, sink);
    bool ok =
        expect(nearf(sink.texture_draw.tint.a, 0.5f), "host opacity folds into the tint alpha");
    s.styles.set(2, styled({{"background-color", "#202020"},
                            {"overflow-x", "hidden"},
                            {"overflow-y", "hidden"},
                            {"opacity", "0.5"}}));
    OrderSink faded;
    (void)paint(s, faded);
    ok = expect(nearf(faded.texture_draw.tint.a, 0.25f),
                "node opacity compounds host opacity into the tint") &&
         ok;
    s.styles.set(2, styled({{"background-color", "#202020"},
                            {"overflow-x", "hidden"},
                            {"overflow-y", "hidden"},
                            {"opacity", "0"}}));
    OrderSink invisible;
    (void)paint(s, invisible);
    ok = expect(invisible.order.find('T') == std::string::npos,
                "a fully transparent surface composites nothing") &&
         ok;
    return ok;
}

// Precedence pins: null texture -> draw() path (mode (a) byte-identical); both set ->
// texture (test_texture_composite_wins). The callback-only and override-beats-callback
// arms are test_callback_surface / test_virtual_overrides_callback below.
bool test_precedence_and_fallback() {
    Fixture fx;
    Scene s;
    // Null texture (device not yet ready / mode (a)): draw runs, no quad.
    TextureSurface bare(nullptr);
    (void)s.host.register_surface(bare, *s.canvas_node);
    s.settle();
    OrderSink sink;
    const std::string order = paint(s, sink);
    bool ok = expect(order == "FFCF", "a null texture leaves the mode-(a) draw untouched");
    ok = expect(bare.draw_calls == 1 && bare.texture_calls == 1,
                "draw ran once after the null texture answer") &&
         ok;
    s.host.detach(*s.canvas_node);
    return ok;
}

// The callback shape, driven by a plain surface through a file-static texture pointer: the
// TextureFn is a free function taking the surface as receiver (the PointerFn pattern), and
// a derived `texture_frame` override wins over an installed callback (the draw/on_pointer
// precedence, one rule for all three).
rhi::Texture* g_callback_texture = nullptr;
canvas::CanvasTextureFrame callback_frame(canvas::CanvasSurface&,
                                          const canvas::CanvasDrawContext&) {
    canvas::CanvasTextureFrame frame;
    frame.texture = g_callback_texture;
    return frame;
}

bool test_callback_surface() {
    Fixture fx;
    Scene s;
    g_callback_texture = fx.tex_a.get();
    canvas::CanvasSurface surface;
    surface.set_texture_fn(&callback_frame);
    (void)s.host.register_surface(surface, *s.canvas_node);
    s.settle();
    OrderSink sink;
    const std::string order = paint(s, sink);
    bool ok = expect(order == "FFTF", "the callback texture composites in the slot");
    ok = expect(sink.texture_draw.texture == fx.tex_a.get(),
                "the quad carries the callback's texture") &&
         ok;
    g_callback_texture = nullptr;
    return ok;
}

bool test_virtual_overrides_callback() {
    Fixture fx;
    Scene s;
    g_callback_texture = fx.tex_b.get();    // the callback would hand back B...
    TextureSurface surface(fx.tex_a.get()); // ...the override hands back A
    surface.set_texture_fn(&callback_frame);
    (void)s.host.register_surface(surface, *s.canvas_node);
    s.settle();
    OrderSink sink;
    (void)paint(s, sink);
    bool ok = expect(sink.texture_draw.texture == fx.tex_a.get(),
                     "the derived texture_frame override wins over the callback");
    g_callback_texture = nullptr;
    return ok;
}

// Resize: texels (128x64) != box (64x32) -> one stretched quad with full uv; the owner
// learns the box through on_bounds_changed (first paint + every change, no repeat at the
// same size), and only then re-renders (here: swaps to a matched texture, then invalidate).
bool test_resize_stretch_and_feedback() {
    Fixture fx;
    Scene s;
    TextureSurface surface(fx.tex_b.get());
    surface.set_texels(128.0f, 64.0f);
    (void)s.host.register_surface(surface, *s.canvas_node);
    s.settle();

    OrderSink sink;
    (void)paint(s, sink);
    bool ok = expect(sink.texture_draws.size() == 1, "mismatched texels still emit one quad");
    ok = expect(nearf(sink.texture_draw.rect.width, 64.0f) &&
                    nearf(sink.texture_draw.rect.height, 32.0f),
                "the quad stretches the texture over the box") &&
         ok;
    ok = expect(surface.bounds_calls == 1, "the first paint fires on_bounds_changed") && ok;
    ok = expect(surface.last_bounds.width == 64.0f && surface.last_bounds.height == 32.0f,
                "the feedback carries the border box") &&
         ok;

    // Same box again: no feedback.
    surface.invalidate();
    OrderSink again;
    (void)paint(s, again);
    ok = expect(surface.bounds_calls == 1, "an unchanged box does not re-fire feedback") && ok;

    // Resize the box: feedback fires with the new size; the old texture still stretches.
    s.canvas_node->set_bounds({10, 10, 32, 16});
    OrderSink resized;
    (void)paint(s, resized);
    ok = expect(surface.bounds_calls == 2, "a box change fires feedback again") && ok;
    ok = expect(surface.last_bounds.width == 32.0f && surface.last_bounds.height == 16.0f,
                "the feedback carries the new box") &&
         ok;
    ok = expect(nearf(resized.texture_draw.rect.width, 32.0f),
                "the quad follows the new box while the texture is stale") &&
         ok;
    // The owner re-renders at the new size off-frame and invalidates: matched again.
    surface.recreate(fx.tex_a.get());
    surface.set_texels(32.0f, 16.0f);
    surface.invalidate();
    OrderSink matched;
    (void)paint(s, matched);
    ok = expect(matched.texture_draw.texture == fx.tex_a.get(),
                "after re-render + invalidate the matched texture composites") &&
         ok;
    ok = expect(surface.bounds_calls == 2, "the matched repaint adds no feedback") && ok;
    return ok;
}

// Device loss (the chart rule, owner-side): loss -> the surface returns null (no quad, and
// draw() as the fallback if the owner has one) -> recreate + invalidate -> composite
// resumes with the new texture. No host restore helper: recreate is the library's call.
bool test_device_loss_and_recovery() {
    Fixture fx;
    Scene s;
    TextureSurface surface(fx.tex_a.get());
    (void)s.host.register_surface(surface, *s.canvas_node);
    s.settle();
    OrderSink before;
    (void)paint(s, before);
    bool ok = expect(before.order.find('T') != std::string::npos, "the texture composites");

    surface.simulate_loss();
    surface.invalidate();
    OrderSink lost;
    (void)paint(s, lost);
    ok = expect(lost.order.find('T') == std::string::npos,
                "after loss the surface returns null and nothing composites") &&
         ok;
    ok = expect(lost.order == "FFCF", "the null falls back to the draw path for that paint") && ok;

    surface.recreate(fx.tex_b.get());
    surface.invalidate();
    OrderSink recovered;
    (void)paint(s, recovered);
    ok = expect(recovered.order.find('T') != std::string::npos,
                "recreate + invalidate resumes the composite") &&
         ok;
    ok = expect(recovered.texture_draw.texture == fx.tex_b.get(),
                "the recovered composite samples the new texture") &&
         ok;
    return ok;
}

// The #1112 cache hazard, pinned: the recorder stores the borrowed pointer, so a settled
// surface's replay samples the recorded texture WITHOUT calling texture_frame again;
// replacing the texture without invalidate replays the OLD pointer (the documented
// hazard); replace + invalidate records the new one. A second paint over a clean tree is
// served by the per-node cache (and, with the subtree cache on, the retained list).
bool test_paint_cache_replays_borrowed_pointer() {
    Fixture fx;
    Scene s;
    TextureSurface surface(fx.tex_a.get());
    (void)s.host.register_surface(surface, *s.canvas_node);

    PaintCache cache;
    tessera::ui::paint::SubtreePaintCache subtree;
    PaintContext context;
    context.node_hook = &s.host;
    context.paint_cache = &cache;
    context.subtree_cache = &subtree;

    OrderSink cold;
    (void)paint_scene(s.root, s.styles, cold, context);
    bool ok = expect(cold.order.find('T') != std::string::npos, "the cold paint composites");
    ok = expect(surface.texture_calls == 1, "the cold paint asked once") && ok;
    const std::uint64_t paints_after_cold = surface.stats().paints;

    // Settled: clean tree, warm cache -> replay, no re-ask. (The canvas node's own slot is
    // part of its per-node record; the subtree list rides along.)
    clear_all(s.root);
    OrderSink warm;
    (void)paint_scene(s.root, s.styles, warm, context);
    ok = expect(warm.order.find('T') != std::string::npos, "the warm paint replays the quad") && ok;
    ok = expect(warm.texture_draw.texture == fx.tex_a.get(),
                "the replay samples the recorded texture") &&
         ok;
    ok = expect(surface.texture_calls == 1, "a cache hit never re-asks texture_frame") && ok;
    ok =
        expect(surface.stats().paints == paints_after_cold, "a replay does not count as a paint") &&
        ok;

    // Replace WITHOUT invalidate: the documented hazard - the old pointer still replays.
    surface.recreate(fx.tex_b.get());
    clear_all(s.root);
    OrderSink stale;
    (void)paint_scene(s.root, s.styles, stale, context);
    ok = expect(stale.texture_draw.texture == fx.tex_a.get(),
                "replace without invalidate replays the OLD texture (the #1112 hazard)") &&
         ok;

    // Replace + invalidate: the new pointer is recorded.
    surface.invalidate();
    OrderSink fresh;
    (void)paint_scene(s.root, s.styles, fresh, context);
    ok = expect(fresh.texture_draw.texture == fx.tex_b.get(),
                "replace + invalidate records and replays the new texture") &&
         ok;
    return ok;
}

// Tick path (ManualClock): advance() swaps the texture off-frame and returns true; the
// host damages the node and the next paint re-queries texture_frame and composites the
// new texture. A settled advance returning false damages nothing.
bool test_tick_swap_repaint() {
    Fixture fx;
    Scene s;
    TextureSurface surface(fx.tex_a.get());
    surface.set_needs_tick(true);
    surface.prepare_swap(fx.tex_b.get());
    (void)s.host.register_surface(surface, *s.canvas_node);
    s.settle();

    tessera::runtime::ManualClock clock;
    clock.advance(0.016);
    const canvas::CanvasHostTick ticked = s.host.tick(clock.now_seconds());
    bool ok = expect(ticked.advanced == 1 && ticked.damaged == 1 && ticked.animating == 1,
                     "the swapping advance damages its node");
    OrderSink sink;
    (void)paint(s, sink);
    ok = expect(sink.texture_draw.texture == fx.tex_b.get(),
                "the next paint composites the texture swapped in advance") &&
         ok;
    ok = expect(near(surface.last_context.now_seconds, 0.016),
                "the frame context carries the ManualClock time") &&
         ok;

    // Settled tick: nothing swaps, nothing damages, the same texture replays.
    clear_all(s.root);
    const canvas::CanvasHostTick idle = s.host.tick(0.016);
    ok = expect(idle.damaged == 0 && idle.animating == 0, "a settled tick damages nothing") && ok;
    ok = expect(!has_flag(s.canvas_node->dirty(), tessera::ui::Dirty::Paint),
                "the settled tick left the node clean") &&
         ok;
    return ok;
}

// Lifetime spot-checks (mode (b) arm of the mode-(a) detach tests): detach stops the
// composite, a surface destroyed while attached unregisters and paints nothing after.
bool test_detach_and_destruction() {
    Fixture fx;
    Scene s;
    {
        TextureSurface surface(fx.tex_a.get());
        (void)s.host.register_surface(surface, *s.canvas_node);
        s.settle();
        s.host.detach(*s.canvas_node);
        OrderSink sink;
        (void)paint(s, sink);
        bool ok =
            expect(sink.order.find('T') == std::string::npos, "after detach no texture composites");
        if (!ok) {
            return false;
        }
    }
    {
        TextureSurface surface(fx.tex_a.get());
        (void)s.host.register_surface(surface, *s.canvas_node);
    } // ~CanvasSurface -> detach()
    bool ok = expect(s.host.size() == 0, "a destroyed surface unregisters itself");
    OrderSink sink;
    (void)paint(s, sink);
    ok = expect(sink.order.find('T') == std::string::npos,
                "no dangling composite after the surface died") &&
         ok;
    // Re-registering after death is a first paint again: resize feedback re-fires.
    TextureSurface again(fx.tex_a.get());
    (void)s.host.register_surface(again, *s.canvas_node);
    s.settle();
    OrderSink repaint;
    (void)paint(s, repaint);
    ok = expect(again.bounds_calls == 1, "a fresh attach re-fires on_bounds_changed") && ok;
    return ok;
}

// Zero-size box: the host's existing guard - nothing composites, nothing is asked.
bool test_zero_size_box() {
    Fixture fx;
    Scene s;
    TextureSurface surface(fx.tex_a.get());
    (void)s.host.register_surface(surface, *s.canvas_node);
    s.canvas_node->set_bounds({10, 10, 0, 0});
    s.settle();
    OrderSink sink;
    s.host.paint_node_content(*s.canvas_node, {10.0f, 10.0f, 0.0f, 0.0f}, 1.0f, sink);
    bool ok = expect(sink.order.empty(), "a zero-size box emits nothing");
    ok = expect(surface.texture_calls == 0 && surface.bounds_calls == 0,
                "a zero-size box asks nothing") &&
         ok;
    return ok;
}

// supports_texture: the GPU sink honors it (true), the wrappers delegate (clipped +
// recorder), and a sink without a texture backend answers false (the CPU sink's rule).
bool test_supports_texture_query() {
    OrderSink bare;
    bool ok = expect(!bare.supports_texture(),
                     "the base sink does not composite textures (the CPU rule)");
    // Batched2DSink needs a renderer; build the minimal null harness (the paint_path_sink
    // pattern, trimmed to what supports_texture needs).
    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    auto target = device->create_render_target(rhi::RenderTargetDesc{{64, 64}});
    auto white = device->create_texture(rhi::TextureDesc{{1, 1}});
    auto pipeline = device->create_pipeline(rhi::PipelineDesc{});
    auto commands = device->create_command_list();
    tessera::rendering::gpu::Batched2DRenderer renderer(*device, *pipeline, *white);
    renderer.begin(*commands, *target, rhi::RenderTargetDesc{{64, 64}});
    Batched2DSink sink(renderer);
    ok = expect(sink.supports_texture(), "Batched2DSink composites caller textures") && ok;

    std::vector<rhi::Scissor> regions = {{0, 0, 64, 64}};
    ClippedPaintSink clipped(sink, regions);
    ok = expect(clipped.supports_texture(), "ClippedPaintSink delegates supports_texture") && ok;

    PaintCache::Recorder recorder(sink);
    ok = expect(recorder.supports_texture(), "the paint-cache recorder delegates it") && ok;
    renderer.end();
    commands->submit();
    return ok;
}

} // namespace

int main() {
    bool ok = test_texture_composite_wins();
    ok = test_opacity_folds_into_tint() && ok;
    ok = test_precedence_and_fallback() && ok;
    ok = test_callback_surface() && ok;
    ok = test_virtual_overrides_callback() && ok;
    ok = test_resize_stretch_and_feedback() && ok;
    ok = test_device_loss_and_recovery() && ok;
    ok = test_paint_cache_replays_borrowed_pointer() && ok;
    ok = test_tick_swap_repaint() && ok;
    ok = test_detach_and_destruction() && ok;
    ok = test_zero_size_box() && ok;
    ok = test_supports_texture_query() && ok;
    if (!ok) {
        tessera::testing::err() << "canvas_texture: FAILURES above\n";
    }
    return ok ? 0 : 1;
}
