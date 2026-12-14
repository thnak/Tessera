// SPDX-License-Identifier: MIT

// Canvas mode (b) (issue #1720) — see canvas_texture_support.hpp for fixtures.

#include "canvas_texture_support.hpp"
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

using namespace canvas_texture_support;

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

} // namespace

int main() {
    bool ok = test_texture_composite_wins();
    ok = test_opacity_folds_into_tint() && ok;
    ok = test_precedence_and_fallback() && ok;
    ok = test_callback_surface() && ok;
    ok = test_virtual_overrides_callback() && ok;
    ok = test_resize_stretch_and_feedback() && ok;
    ok = test_device_loss_and_recovery() && ok;
    if (!ok) {
        tessera::testing::err() << "canvas_texture: FAILURES above\n";
    }
    return ok ? 0 : 1;
}
