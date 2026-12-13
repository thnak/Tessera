// SPDX-License-Identifier: MIT
//
// Canvas seam (P18, docs/design/canvas-seam.md): the surface/host lifetime, the in-pass paint
// slot (after background/borders, inside the overflow clip, before children), opacity, the
// tick/dirty contract ("no change, no dirty"), independence of two surfaces, and hook removal.
// A recording sink and a ManualClock; no GPU, no wall clock.

#include "paint_cache_test_support.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/canvas/canvas_host.hpp"
#include "tessera/ui/canvas/canvas_surface.hpp"
#include "tessera/ui/scene/node_builder.hpp"

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

namespace {

namespace canvas = tessera::ui::canvas;
using namespace paint_cache_test;
using tessera::ui::has_flag;

// One letter per bridge emit: F = fill_rect (background/border), C = the surface's marker
// rect, so the order is the subject of the test. Clips record their depth at the C, which is
// how the overflow-clip behaviour is asserted without a rasterizer.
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
    void draw_text(const TextDraw& run) override {
        text += run.text;
    }
    [[nodiscard]] bool supports_transform() const override {
        return false; // axis-aligned boxes only; the border box is the sink space
    }

    std::string order;
    std::string text;
    int clip_depth = 0;
    int clip_depth_at_canvas = -1;
    Rect last_clip{};
    Rect canvas_rect{};
};

// A derived surface: draws one marker rect in its bounds, advances a tiny state machine that
// settles after `frames` ticks, and records what the host told it.
class MarkerSurface final : public canvas::CanvasSurface {
public:
    explicit MarkerSurface(int frames_to_settle = 0)
        : settle_after(frames_to_settle) {}

    void draw(tessera::ui::paint::PaintSink& sink,
              const canvas::CanvasDrawContext& context) const override {
        last_bounds = context.bounds;
        last_opacity = context.opacity;
        last_now = context.now_seconds;
        const Color marker{1.0f, 0.0f, 0.0f, 1.0f};
        sink.fill_rect(context.bounds, marker);
    }

    bool advance(double dt_seconds) override {
        ++advance_calls;
        last_dt = dt_seconds;
        return settle_after > 0 && advance_calls <= settle_after;
    }

    int advance_calls = 0;
    int settle_after = 0;
    double last_dt = -1.0;
    mutable Rect last_bounds{};
    mutable float last_opacity = -1.0f;
    mutable double last_now = -1.0;
};

// Callback surface (no derivation): the path an app's plain function takes.

void callback_draw(tessera::ui::paint::PaintSink& sink, const canvas::CanvasDrawContext& context) {
    sink.fill_rect(context.bounds, Color{1.0f, 0.0f, 0.0f, 1.0f});
}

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
        // A later sibling covering the canvas's right half, in tree order after it.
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

bool test_registration_and_dirty() {
    Scene s;
    MarkerSurface surface;
    bool ok =
        expect(surface.node() == nullptr && !surface.attached(), "a fresh surface is unattached");
    ok = expect(s.host.register_surface(surface, *s.canvas_node),
                "registering an unattached surface succeeds");
    ok = expect(surface.attached() && surface.node() == s.canvas_node,
                "the surface borrows its node");
    ok = expect(has_flag(s.canvas_node->dirty(), tessera::ui::Dirty::Paint) &&
                    has_flag(s.canvas_node->dirty(), tessera::ui::Dirty::Render),
                "registration marks the node paint+render dirty");
    ok = expect(!s.host.register_surface(surface, *s.canvas_node),
                "a second registration of one surface fails");
    MarkerSurface other;
    ok = expect(!s.host.register_surface(other, *s.canvas_node),
                "a second surface on one node fails");
    ok = expect(!other.attached(), "the refused surface stays unattached") && ok;
    return ok;
}

bool test_paint_slot_and_clip() {
    Scene s;
    MarkerSurface surface;
    (void)s.host.register_surface(surface, *s.canvas_node);
    s.settle();
    OrderSink sink;
    const std::string order = paint(s, sink);
    // root F, canvas node F (background) then C (the surface), then the covering sibling F:
    // the surface sits in its node's slot, under later siblings.
    bool ok = expect(order == "FFCF", "the surface draws in its node's paint slot");
    ok =
        expect(sink.clip_depth_at_canvas == 1, "the surface draws inside the node's overflow clip");
    ok = expect(sink.last_clip.x == 10.0f && sink.last_clip.y == 10.0f &&
                    sink.last_clip.width == 64.0f && sink.last_clip.height == 32.0f,
                "the clip is the canvas border box (no padding/border)");
    ok = expect(surface.last_bounds.x == 10.0f && surface.last_bounds.y == 10.0f &&
                    surface.last_bounds.width == 64.0f && surface.last_bounds.height == 32.0f,
                "the draw context bounds are the border box in sink space");
    ok = expect(surface.stats().paints == 1, "one paint recorded") && ok;
    return ok;
}

bool test_opacity_passthrough() {
    Scene s;
    MarkerSurface surface;
    (void)s.host.register_surface(surface, *s.canvas_node, 0.5f);
    s.settle();
    OrderSink sink;
    (void)paint(s, sink);
    bool ok = expect(near(surface.last_opacity, 0.5),
                     "the host opacity multiplies into the draw context");
    // The node's own opacity compounds through the paint pass's effective opacity.
    s.styles.set(2, styled({{"background-color", "#202020"}, {"opacity", "0.5"}}));
    OrderSink faded;
    (void)paint(s, faded);
    ok = expect(near(surface.last_opacity, 0.25), "node opacity compounds host opacity") && ok;
    return ok;
}

bool test_invalidate_marks_dirty() {
    Scene s;
    MarkerSurface surface;
    (void)s.host.register_surface(surface, *s.canvas_node);
    s.settle();
    surface.invalidate();
    bool ok = expect(has_flag(s.canvas_node->dirty(), tessera::ui::Dirty::Paint) &&
                         has_flag(s.canvas_node->dirty(), tessera::ui::Dirty::Render),
                     "invalidate marks paint+render dirty");
    ok = expect(surface.stats().invalidations >= 2,
                "the invalidation is counted (register + invalidate)");
    // Unattached: a no-op that must not crash or dirty anything.
    MarkerSurface free;
    free.invalidate();
    ok = expect(!free.attached(), "an unattached invalidate is a no-op") && ok;
    return ok;
}

bool test_tick_settled_surface_is_free() {
    Scene s;
    MarkerSurface surface(2); // settles after two advancing frames
    surface.set_needs_tick(true);
    (void)s.host.register_surface(surface, *s.canvas_node);
    s.settle();

    tessera::runtime::ManualClock clock;
    clock.advance(0.016);
    const canvas::CanvasHostTick first = s.host.tick(clock.now_seconds() - 0.0);
    bool ok = expect(first.advanced == 1 && first.damaged == 1 && first.animating == 1,
                     "a still-animating surface damages its node");
    ok = expect(has_flag(s.canvas_node->dirty(), tessera::ui::Dirty::Paint),
                "the animating tick dirtied the node");

    s.settle();
    clock.advance(0.016);
    const canvas::CanvasHostTick second = s.host.tick(0.016);
    ok = expect(second.advanced == 1 && second.damaged == 1, "the second frame still owes");
    s.settle();
    const canvas::CanvasHostTick third = s.host.tick(0.016);
    ok = expect(third.advanced == 1 && third.damaged == 0 && third.animating == 0,
                "a settled surface's tick damages nothing");
    ok = expect(!has_flag(s.canvas_node->dirty(), tessera::ui::Dirty::Paint),
                "no change, no dirty: the settled tick left the node clean");
    ok = expect(near(surface.now_seconds(), 0.048), "the simulation clock accumulated the dts");
    ok = expect(near(surface.last_dt, 0.016), "advance received the tick dt") && ok;

    // A surface that never asked for ticks is never advanced, even while others run.
    Scene s2;
    MarkerSurface quiet;
    (void)s2.host.register_surface(quiet, *s2.canvas_node);
    s2.settle();
    const canvas::CanvasHostTick quiet_tick = s2.host.tick(0.016);
    ok = expect(quiet_tick.advanced == 0 && quiet.advance_calls == 0 &&
                    !has_flag(s2.canvas_node->dirty(), tessera::ui::Dirty::Paint),
                "a non-ticking surface is never advanced and never dirtied");
    return ok;
}

bool test_duplicate_node_ids_are_distinct_nodes() {
    Node root{42};
    Node* first = &root.add_child(std::make_unique<Node>(42));
    Node* second = &root.add_child(std::make_unique<Node>(42));
    canvas::CanvasHost host;
    MarkerSurface surface;

    bool ok = expect(host.register_surface(surface, *first),
                     "the first node with a repeated caller-chosen id registers");
    ok = expect(host.hosts(*first) && !host.hosts(*second),
                "host lookup follows node object identity, not the repeated id") &&
         ok;
    ok = expect(host.surface(*second) == nullptr,
                "the distinct node with the same id has no surface") &&
         ok;

    OrderSink sink;
    host.paint_node_content(*second, {0.0f, 0.0f, 10.0f, 10.0f}, 1.0f, sink);
    ok = expect(sink.order.empty() && surface.stats().paints == 0,
                "painting the unhosted duplicate emits nothing") &&
         ok;

    host.detach(*second);
    ok = expect(surface.attached() && host.size() == 1,
                "detaching the unhosted duplicate leaves the real host entry attached") &&
         ok;

    host.paint_node_content(*first, {0.0f, 0.0f, 10.0f, 10.0f}, 1.0f, sink);
    ok = expect(sink.order == "C" && surface.stats().paints == 1,
                "the hosted duplicate still paints through its own entry") &&
         ok;

    host.detach(*first);
    ok = expect(!surface.attached() && host.size() == 0,
                "detaching the hosted node removes its entry") &&
         ok;
    return ok;
}

bool test_detach_before_destroy() {
    Scene s;
    {
        MarkerSurface surface;
        (void)s.host.register_surface(surface, *s.canvas_node);
        s.settle();
        s.host.detach(*s.canvas_node);
        bool ok = expect(!surface.attached() && s.host.size() == 0, "detach clears both sides");
        ok = expect(has_flag(s.canvas_node->dirty(), tessera::ui::Dirty::Paint),
                    "detach dirties so the box repaints without the surface");
        OrderSink sink;
        (void)paint(s, sink);
        ok = expect(sink.order.find('C') == std::string::npos,
                    "after detach nothing draws into the box");
        // Double detach is a no-op (the surface destructor will call it again).
        s.host.detach(*s.canvas_node);
        ok = expect(s.host.size() == 0, "a double detach is a no-op") && ok;
        if (!ok) {
            return false;
        }
    }
    // The surface died detached; the node and host are still usable.
    MarkerSurface again;
    bool ok = expect(s.host.register_surface(again, *s.canvas_node),
                     "the node re-hosts after a detached surface died");
    s.host.detach(*s.canvas_node);
    return ok;
}

bool test_surface_destructor_detaches() {
    Scene s;
    {
        MarkerSurface surface;
        (void)s.host.register_surface(surface, *s.canvas_node);
    } // ~CanvasSurface -> detach()
    bool ok = expect(s.host.size() == 0, "a destroyed surface unregisters itself");
    OrderSink sink;
    (void)paint(s, sink);
    ok = expect(sink.order.find('C') == std::string::npos,
                "no dangling paint after the surface died");
    return ok;
}

bool test_two_surfaces_are_independent() {
    Node root{1};
    root.set_bounds({0, 0, 200, 100});
    Node* first = &root.add_child(std::make_unique<Node>(2));
    first->set_bounds({10, 10, 64, 32});
    Node* second = &root.add_child(std::make_unique<Node>(3));
    second->set_bounds({100, 10, 64, 32});
    CountingStyles styles;
    styles.set(1, styled({{"background-color", "#101010"}}));
    styles.set(2, styled({{"background-color", "#202020"}}));
    styles.set(3, styled({{"background-color", "#303030"}}));
    canvas::CanvasHost host;
    MarkerSurface a;
    MarkerSurface b;
    a.set_needs_tick(true);
    (void)host.register_surface(a, *first);
    (void)host.register_surface(b, *second);
    clear_all(root);

    const canvas::CanvasHostTick tick = host.tick(0.016);
    bool ok = expect(tick.advanced == 1 && tick.damaged == 0,
                     "only the ticking surface advanced; it settled at once");
    ok = expect(b.advance_calls == 0, "the second surface was not advanced") && ok;
    ok = expect(!has_flag(first->dirty(), tessera::ui::Dirty::Paint) &&
                    !has_flag(second->dirty(), tessera::ui::Dirty::Paint),
                "neither node was dirtied by a settled tick");

    b.invalidate();
    ok = expect(has_flag(second->dirty(), tessera::ui::Dirty::Paint) &&
                    !has_flag(first->dirty(), tessera::ui::Dirty::Paint),
                "invalidating one surface dirties only its node");

    OrderSink sink;
    PaintContext context;
    context.node_hook = &host;
    (void)paint_scene(root, styles, sink, context);
    // root F, first node F+C, second node F+C: each surface in its own node's slot.
    ok = expect(sink.order == "FFCFC", "both surfaces painted in their own slots") && ok;
    ok = expect(a.stats().paints == 1 && b.stats().paints == 1,
                "each surface painted once, independently");
    // Detaching one leaves the other's paint untouched.
    host.detach(*second);
    OrderSink after;
    (void)paint_scene(root, styles, after, context);
    ok = expect(a.stats().paints == 2 && b.stats().paints == 1,
                "detaching one surface leaves the other painting");
    return ok;
}

bool test_hook_removal_and_host_destruction() {
    Scene s;
    MarkerSurface surface;
    (void)s.host.register_surface(surface, *s.canvas_node);
    s.settle();
    // Removing the hook (null context) paints nothing, exactly like no host at all.
    OrderSink bare;
    (void)paint_scene(s.root, s.styles, bare, PaintContext{});
    bool ok = expect(bare.order.find('C') == std::string::npos,
                     "without the hook the surface does not paint");
    // Destroying a host while a surface is attached detaches the surface rather than
    // leaving it pointing at a dead host (its destructor then has nothing to do).
    MarkerSurface held;
    {
        canvas::CanvasHost short_lived;
        (void)short_lived.register_surface(held, *s.canvas_node);
    }
    ok = expect(!held.attached(), "host destruction detaches its surfaces") && ok;
    ok = expect(s.host.size() == 1, "the surviving host is unaffected") && ok;
    return ok;
}

bool test_callback_surface() {
    Scene s;
    canvas::CanvasSurface surface;
    surface.set_draw(&callback_draw);
    (void)s.host.register_surface(surface, *s.canvas_node);
    s.settle();
    OrderSink sink;
    (void)paint(s, sink);
    bool ok = expect(sink.order == "FFCF", "the callback surface paints in the slot");
    // No callback: the default draw emits nothing and does not crash.
    canvas::CanvasSurface silent;
    s.host.detach(*s.canvas_node);
    (void)s.host.register_surface(silent, *s.canvas_node);
    OrderSink quiet_sink;
    (void)paint(s, quiet_sink);
    ok = expect(quiet_sink.order.find('C') == std::string::npos,
                "a surface with no draw paints an empty box");
    return ok;
}

} // namespace

int main() {
    bool ok = test_registration_and_dirty();
    ok = test_paint_slot_and_clip() && ok;
    ok = test_opacity_passthrough() && ok;
    ok = test_invalidate_marks_dirty() && ok;
    ok = test_tick_settled_surface_is_free() && ok;
    ok = test_duplicate_node_ids_are_distinct_nodes() && ok;
    ok = test_detach_before_destroy() && ok;
    ok = test_surface_destructor_detaches() && ok;
    ok = test_two_surfaces_are_independent() && ok;
    ok = test_hook_removal_and_host_destruction() && ok;
    ok = test_callback_surface() && ok;
    if (!ok) {
        tessera::testing::err() << "canvas_surface: FAILURES above\n";
    }
    return ok ? 0 : 1;
}
