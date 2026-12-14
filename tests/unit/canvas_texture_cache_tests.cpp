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
    bool ok = test_paint_cache_replays_borrowed_pointer();
    ok = test_tick_swap_repaint() && ok;
    ok = test_detach_and_destruction() && ok;
    ok = test_zero_size_box() && ok;
    ok = test_supports_texture_query() && ok;
    if (!ok) {
        tessera::testing::err() << "canvas_texture_cache: FAILURES above\n";
    }
    return ok ? 0 : 1;
}
