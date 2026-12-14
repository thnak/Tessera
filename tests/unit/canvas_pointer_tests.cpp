// SPDX-License-Identifier: MIT
//
// Canvas pointer forwarding (issue #1704, docs/design/canvas-seam.md section 5): a
// CanvasSurface with only a pointer handler receives the down/move(outside the box)/up and
// down/cancel streams node-local through the real InputRouter - no hand-subscription, no
// scene->local mapping by the owner. A virtual override wins over the callback (the draw
// precedence), the binding-cap degradation is queryable, detach removes exactly the host's
// bindings, and a freehand stroke painted through draw_path is the end-to-end pin. No GPU.

#include "paint_cache_test_support.hpp"
#include "tessera/rendering/path/path_model.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/canvas/canvas_host.hpp"
#include "tessera/ui/canvas/canvas_surface.hpp"
#include "tessera/ui/paint/path_draw.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node_builder.hpp"

#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace canvas = tessera::ui::canvas;
using namespace paint_cache_test;
using tessera::ui::has_flag;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::PointerKind;

struct Scene {
    Node root{1};
    Node* canvas_node = nullptr;
    CountingStyles styles;
    canvas::CanvasHost host;

    Scene() {
        root.set_bounds({0, 0, 300, 200});
        canvas_node = &root.add_child(std::make_unique<Node>(2));
        canvas_node->set_element_kind(tessera::ui::ElementKind::Canvas);
        canvas_node->set_bounds({20, 20, 100, 60});
        styles.set(1, styled({{"background-color", "#101010"}}));
        styles.set(2, styled({{"background-color", "#202020"},
                              {"overflow-x", "hidden"},
                              {"overflow-y", "hidden"}}));
    }
};

InputEvent pointer(InputEventType type, float x, float y, std::uint32_t pointer_id = 0) {
    InputEvent input;
    input.type = type;
    input.x = x;
    input.y = y;
    input.pointer_id = pointer_id;
    return input;
}

// The minimal freehand owner: builds a stroke from delivered points and paints it back through
// draw_path. This is the whole user pattern the seam offers - no bundled stroke store.
class FreehandSurface final : public canvas::CanvasSurface {
public:
    void on_pointer(const canvas::CanvasPointerEvent& event) override {
        ++calls;
        last = event;
        log.push_back(event);
        if (event.phase == canvas::CanvasPointerEvent::Phase::Down) {
            stroke.clear();
            stroke.push_back({event.x, event.y});
        } else if (event.phase == canvas::CanvasPointerEvent::Phase::Move) {
            stroke.push_back({event.x, event.y});
        } else if (event.phase == canvas::CanvasPointerEvent::Phase::Cancel) {
            stroke.clear();
            cancelled = true;
        } else {
            committed = true;
        }
        invalidate();
    }

    void draw(tessera::ui::paint::PaintSink& sink,
              const canvas::CanvasDrawContext& context) const override {
        if (stroke.size() < 2) {
            return;
        }
        using tessera::rendering::path::SegmentKind;
        std::vector<tessera::rendering::path::PathSegment> segments;
        segments.push_back(
            {SegmentKind::move_to,
             {context.bounds.x + stroke.front().first, context.bounds.y + stroke.front().second},
             {},
             {}});
        for (std::size_t i = 1; i < stroke.size(); ++i) {
            segments.push_back(
                {SegmentKind::line_to,
                 {context.bounds.x + stroke[i].first, context.bounds.y + stroke[i].second},
                 {},
                 {}});
        }
        tessera::ui::paint::PathDraw path;
        path.rect = context.bounds;
        path.segments = segments;
        path.stroke_color = Color{0.0f, 0.0f, 0.0f, 1.0f};
        path.stroke_width = 2.0f;
        path.path_id = 7;
        path.path_version = ++draw_version;
        sink.draw_path(path);
    }

    std::vector<canvas::CanvasPointerEvent> log;
    canvas::CanvasPointerEvent last{};
    std::vector<std::pair<float, float>> stroke;
    int calls = 0;
    bool committed = false;
    bool cancelled = false;
    mutable std::uint32_t draw_version = 0;
};

// A recording sink that sees path draws (slot order via letters, like canvas_path_tests).
class StrokeSink final : public PaintSink {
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
        path_segments = draw.segments.size();
    }

    std::string order;
    std::size_t path_segments = 0;
};

bool near(float a, float b) {
    return std::fabs(a - b) < 1e-4f;
}

bool test_freehand_stroke_end_to_end() {
    Scene s;
    FreehandSurface surface;
    (void)s.host.register_surface(surface, *s.canvas_node);
    clear_all(s.root);

    tessera::ui::InputRouter router;
    // Down inside (scene 50,40 -> node-local 30,20), move outside the box to the right (scene
    // 190,100 -> node-local 170,80 past the 100x60 extent), then up. Capture keeps the stream.
    router.dispatch(s.root, pointer(InputEventType::PointerDown, 50, 40));
    router.dispatch(s.root, pointer(InputEventType::PointerMove, 190, 100));
    router.dispatch(s.root, pointer(InputEventType::PointerUp, 190, 100));

    bool ok = expect(surface.calls == 3, "down/move/up all forwarded");
    ok = expect(surface.log.size() == 3, "three deliveries recorded");
    ok = expect(surface.log[0].phase == canvas::CanvasPointerEvent::Phase::Down &&
                    near(surface.log[0].x, 30.0f) && near(surface.log[0].y, 20.0f),
                "down arrived node-local");
    ok = expect(surface.log[1].phase == canvas::CanvasPointerEvent::Phase::Move &&
                    near(surface.log[1].x, 170.0f) && near(surface.log[1].y, 80.0f),
                "move outside the box arrived past the edge (capture)");
    ok = expect(surface.log[1].width == 100.0f && surface.log[1].height == 60.0f,
                "the delivery carries the box extent");
    ok = expect(surface.log[2].phase == canvas::CanvasPointerEvent::Phase::Up && surface.committed,
                "up committed the stroke");
    ok = expect(surface.stats().pointer_events == 3, "forwarded deliveries are counted");
    ok = expect(has_flag(s.canvas_node->dirty(), tessera::ui::Dirty::Paint),
                "the handler's invalidate dirtied the node");

    // Paint after invalidate: the owner's stroke goes out as one path draw in the node's slot.
    StrokeSink sink;
    PaintContext context;
    context.node_hook = &s.host;
    (void)paint_scene(s.root, s.styles, sink, context);
    ok = expect(sink.order == "FFP", "the stroke paints in the node's slot through draw_path");
    ok = expect(sink.path_segments == 2, "the stroke is one move + one line");
    return ok;
}

bool test_cancel_discards_stroke() {
    Scene s;
    FreehandSurface surface;
    (void)s.host.register_surface(surface, *s.canvas_node);
    clear_all(s.root);

    tessera::ui::InputRouter router;
    router.dispatch(s.root, pointer(InputEventType::PointerDown, 50, 40));
    router.dispatch(s.root, pointer(InputEventType::PointerMove, 60, 50));
    const auto cancelled =
        router.dispatch(s.root, pointer(InputEventType::PointerCancel, 500, 500));
    bool ok = expect(cancelled.dispatched, "cancel dispatched through the router");
    ok = expect(cancelled.type == tessera::ui::EventType::PointerCancel, "cancel result type");
    ok = expect(surface.cancelled && surface.stroke.empty(),
                "the surface learned it was cancelled and discarded the stroke");
    ok = expect(surface.last.phase == canvas::CanvasPointerEvent::Phase::Cancel &&
                    near(surface.last.x, 480.0f) && near(surface.last.y, 480.0f),
                "cancel arrived node-local, far past the edge");
    ok = expect(router.captured() == nullptr && router.hovered() == nullptr &&
                    router.active() == nullptr,
                "cancel released capture, hover and active");
    // A second cancel for the same pointer delivers nothing.
    const auto recancelled =
        router.dispatch(s.root, pointer(InputEventType::PointerCancel, 50, 40));
    ok = expect(!recancelled.dispatched, "a second cancel is silent");
    ok = expect(surface.stats().pointer_events == 3, "no extra delivery was counted");
    return ok;
}

bool test_second_pointer_is_independent() {
    Scene s;
    FreehandSurface surface;
    (void)s.host.register_surface(surface, *s.canvas_node);
    clear_all(s.root);

    tessera::ui::InputRouter router;
    InputEvent down_b = pointer(InputEventType::PointerDown, 30, 30, 1);
    down_b.pointer_kind = PointerKind::Touch;
    InputEvent down_a = pointer(InputEventType::PointerDown, 50, 40, 0);
    router.dispatch(s.root, down_b);
    router.dispatch(s.root, down_a);
    InputEvent move_b = pointer(InputEventType::PointerMove, 40, 45, 1);
    move_b.pointer_kind = PointerKind::Touch;
    router.dispatch(s.root, move_b);
    InputEvent cancel_b = pointer(InputEventType::PointerCancel, 40, 45, 1);
    cancel_b.pointer_kind = PointerKind::Touch;
    router.dispatch(s.root, cancel_b);

    bool ok = expect(surface.log.size() == 4, "both pointers delivered their sequences");
    int id0 = 0;
    int id1 = 0;
    for (const canvas::CanvasPointerEvent& event : surface.log) {
        if (event.pointer_id == 0) {
            ++id0;
        } else if (event.pointer_id == 1) {
            ++id1;
        }
    }
    ok = expect(id0 == 1 && id1 == 3, "pointer ids distinguish the two strokes");
    ok = expect(surface.log[2].pointer_kind == PointerKind::Touch, "the touch kind is forwarded");
    ok = expect(router.captured(0) == s.canvas_node, "the mouse pointer is still captured");
    ok = expect(router.captured(1) == nullptr, "the touch pointer was released by its cancel");
    return ok;
}

int counted = 0;

void counting_pointer(canvas::CanvasSurface& surface, const canvas::CanvasPointerEvent& event) {
    (void)surface;
    (void)event;
    ++counted;
}

class OverrideSurface final : public canvas::CanvasSurface {
public:
    void on_pointer(const canvas::CanvasPointerEvent& event) override {
        (void)event;
        ++overridden;
    }
    int overridden = 0;
};

bool test_virtual_wins_over_callback() {
    Scene s;
    OverrideSurface surface;
    surface.set_pointer_handler(&counting_pointer);
    (void)s.host.register_surface(surface, *s.canvas_node);
    clear_all(s.root);

    tessera::ui::InputRouter router;
    router.dispatch(s.root, pointer(InputEventType::PointerDown, 50, 40));
    bool ok = expect(surface.overridden == 1, "the virtual override received the delivery");
    ok = expect(counted == 0, "the callback did not run while the virtual is overridden");
    ok = expect(surface.stats().pointer_events == 1, "the delivery is still counted");
    return ok;
}

bool test_callback_surface_receives() {
    Scene s;
    canvas::CanvasSurface surface;
    surface.set_pointer_handler(&counting_pointer);
    (void)s.host.register_surface(surface, *s.canvas_node);
    clear_all(s.root);

    tessera::ui::InputRouter router;
    router.dispatch(s.root, pointer(InputEventType::PointerDown, 50, 40));
    router.dispatch(s.root, pointer(InputEventType::PointerUp, 50, 40));
    bool ok = expect(counted == 2, "the callback received down and up");
    ok = expect(surface.stats().pointer_events == 2, "deliveries counted for a callback surface");
    // A null callback restores the no-op default (delivery still counts, nothing crashes).
    surface.set_pointer_handler(nullptr);
    router.dispatch(s.root, pointer(InputEventType::PointerDown, 50, 40));
    ok = expect(counted == 2 && surface.stats().pointer_events == 3,
                "a null callback is a counted no-op");
    return ok;
}

void user_binding(void* context, const tessera::ui::Event& event) {
    (void)event;
    ++*static_cast<int*>(context);
}

bool test_binding_cap_degradation() {
    Scene s;
    FreehandSurface surface;
    // Pre-fill five of the eight shared slots with the owner's own bindings, so only three of the
    // four host forwardings fit. Registration must still succeed (paint is the primary contract)
    // and never evict a user binding.
    int user_hits = 0;
    for (int i = 0; i < 5; ++i) {
        (void)s.canvas_node->bind_event(tessera::ui::EventType::PointerMove, &user_binding,
                                        &user_hits);
    }
    bool ok = expect(s.host.register_surface(surface, *s.canvas_node),
                     "registration succeeds under a nearly-full binding table");
    ok = expect(s.host.pointer_input_installed(surface) == 3,
                "three of four forwardings installed (the cap starved the fourth)");
    ok = expect(s.canvas_node->event_bindings().size() == 8, "the table is full, nothing evicted");

    clear_all(s.root);
    tessera::ui::InputRouter router;
    router.dispatch(s.root, pointer(InputEventType::PointerDown, 50, 40));
    router.dispatch(s.root, pointer(InputEventType::PointerMove, 60, 50));
    ok = expect(user_hits == 5, "the owner's own move bindings still fire (all five)");
    ok = expect(surface.calls == 2, "the installed forwardings (down, move) still deliver");

    // Detach removes exactly the three host bindings; the five user bindings stay.
    s.host.detach(*s.canvas_node);
    ok = expect(s.canvas_node->event_bindings().size() == 5,
                "detach removed only the host bindings");
    router.dispatch(s.root, pointer(InputEventType::PointerMove, 70, 60));
    ok = expect(surface.calls == 2, "no delivery after detach");
    ok = expect(user_hits == 10, "the user's bindings survive detach and still fire (all five)");
    return ok;
}

bool test_detach_silences_surface() {
    Scene s;
    FreehandSurface surface;
    (void)s.host.register_surface(surface, *s.canvas_node);
    clear_all(s.root);

    tessera::ui::InputRouter router;
    router.dispatch(s.root, pointer(InputEventType::PointerDown, 50, 40));
    bool ok = expect(surface.calls == 1, "down delivered while attached");
    ok = expect(s.host.pointer_input_installed(surface) == 4,
                "all four forwardings installed on a clean node");

    s.host.detach(*s.canvas_node);
    ok = expect(s.host.pointer_input_installed(surface) == 0, "nothing installed after detach");
    ok = expect(s.canvas_node->event_bindings().empty(), "detach uninstalled every forwarding");
    router.dispatch(s.root, pointer(InputEventType::PointerMove, 60, 50));
    router.dispatch(s.root, pointer(InputEventType::PointerUp, 60, 50));
    ok = expect(surface.calls == 1, "no delivery after detach");
    return ok;
}

bool test_surface_death_mid_gesture() {
    Scene s;
    tessera::ui::InputRouter router;
    {
        FreehandSurface surface;
        (void)s.host.register_surface(surface, *s.canvas_node);
        clear_all(s.root);
        router.dispatch(s.root, pointer(InputEventType::PointerDown, 50, 40));
        // The surface dies mid-gesture: its destructor detaches, uninstalling the bindings, so
        // the router's pruned capture falls back to a hit target and no thunk dereferences the
        // dead surface.
    }
    bool ok = expect(s.host.size() == 0, "a destroyed surface unregisters itself");
    ok = expect(s.canvas_node->event_bindings().empty(),
                "the dead surface's bindings were uninstalled");
    const auto move = router.dispatch(s.root, pointer(InputEventType::PointerMove, 60, 50));
    ok = expect(move.dispatched && move.target == s.canvas_node,
                "post-mortem moves fall back to hit testing, nothing dangles");
    return ok;
}

bool test_host_destruction_uninstalls() {
    Scene s;
    FreehandSurface surface;
    {
        canvas::CanvasHost short_lived;
        (void)short_lived.register_surface(surface, *s.canvas_node);
    }
    bool ok = expect(!surface.attached(), "host destruction detaches its surfaces");
    ok = expect(s.canvas_node->event_bindings().empty(),
                "host destruction uninstalled the forwardings");
    tessera::ui::InputRouter router;
    router.dispatch(s.root, pointer(InputEventType::PointerDown, 50, 40));
    ok = expect(surface.calls == 0, "no delivery after host destruction");
    return ok;
}

} // namespace

int main() {
    counted = 0;
    bool ok = test_freehand_stroke_end_to_end();
    ok = test_cancel_discards_stroke() && ok;
    ok = test_second_pointer_is_independent() && ok;
    ok = test_virtual_wins_over_callback() && ok;
    ok = test_callback_surface_receives() && ok;
    ok = test_binding_cap_degradation() && ok;
    ok = test_detach_silences_surface() && ok;
    ok = test_surface_death_mid_gesture() && ok;
    ok = test_host_destruction_uninstalls() && ok;
    if (!ok) {
        tessera::testing::err() << "canvas_pointer: FAILURES above\n";
        return 1;
    }
    tessera::testing::out() << "canvas_pointer: ok\n";
    return 0;
}
