// SPDX-License-Identifier: MIT
//
// Canvas from TSX, end to end (P18, docs/design/canvas-seam.md section 5). `CanvasPage.g.hpp`
// is generated at build time by codegen_canvas_tsx_emit from a page with a
// `<Canvas id="hero" label onClick>` box and an aria-labelled second Canvas; this test
// builds the page, checks codegen emitted the right element kind, accessible names and
// click handler, then registers a real canvas::CanvasSurface into the hero box by id and
// paints it in its slot through the NodePaintHook route.

#include "CanvasPage.hpp"
#include "paint_cache_test_support.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/canvas/canvas_host.hpp"
#include "tessera/ui/canvas/canvas_surface.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_builder.hpp"

#include <memory>
#include <string>

namespace {

namespace canvas = tessera::ui::canvas;
using namespace paint_cache_test;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

const Node* find_by_id(const Node& node, std::string_view id) {
    if (node.element_id() == id) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const Node* found = find_by_id(*child, id)) {
            return found;
        }
    }
    return nullptr;
}

std::string aria_of(const Node& node, std::string_view name) {
    for (const auto& attr : node.aria_attributes()) {
        if (attr.name == name) {
            return std::string(attr.value);
        }
    }
    return {};
}

class Marker final : public canvas::CanvasSurface {
public:
    void draw(tessera::ui::paint::PaintSink& sink,
              const canvas::CanvasDrawContext& context) const override {
        ++draws;
        last_bounds = context.bounds;
        sink.fill_rect(context.bounds, Color{1.0f, 0.0f, 0.0f, 1.0f});
    }
    mutable int draws = 0;
    mutable Rect last_bounds{};
};

void test_generated_canvas_box() {
    demo::CanvasPage page;
    Node root(900);
    page.build(root);
    const Node* hero = find_by_id(root, "hero");
    check(hero != nullptr, "codegen built the hero Canvas node");
    if (hero == nullptr) {
        return;
    }
    check(hero->element_kind() == tessera::ui::ElementKind::Canvas,
          "the hero node has element kind Canvas");
    // The fixture's onPointerCancel emitted a scene PointerCancel binding (issue #1704): the
    // codegen table gained the row and the payload is the pointer payload.
    check(hero->has_event_binding(tessera::ui::EventType::PointerCancel),
          "onPointerCancel bound a scene PointerCancel binding");
    check(hero->has_event_binding(tessera::ui::EventType::Click), "onClick still binds Click");
    check(aria_of(*hero, "aria-label") == "Hero animation",
          "Canvas.label became the accessible name");
    const Node* badge = find_by_id(root, "badge");
    check(badge != nullptr, "codegen built the badge Canvas node");
    if (badge != nullptr) {
        check(aria_of(*badge, "aria-label") == "Badge",
              "an explicit aria-label wins over Canvas.label");
    }
}

tessera::ui::InputEvent pointer_input(tessera::ui::InputEventType type, float x, float y) {
    tessera::ui::InputEvent input;
    input.type = type;
    input.x = x;
    input.y = y;
    return input;
}

void test_pointer_cancel_fires_generated_binding() {
    // A real PointerCancel input fires the generated onPointerCancel binding through the real
    // InputRouter (issue #1704): down focuses/captures the generated Canvas, then cancel
    // dispatches the scene event node-local with the box extent.
    demo::CanvasPage page;
    Node root(902);
    page.build(root);
    root.set_bounds({0, 0, 400, 400});
    const Node* hero = find_by_id(root, "hero");
    check(hero != nullptr, "the hero box exists for the cancel pin");
    if (hero == nullptr) {
        return;
    }
    const_cast<Node&>(*hero).set_bounds({20, 30, 320, 180});
    tessera::ui::InputRouter router;
    router.dispatch(root, pointer_input(tessera::ui::InputEventType::PointerDown, 40, 50));
    const auto cancelled =
        router.dispatch(root, pointer_input(tessera::ui::InputEventType::PointerCancel, 40, 50));
    check(cancelled.dispatched, "the generated Canvas received the scene PointerCancel");
    check(cancelled.type == tessera::ui::EventType::PointerCancel, "cancel result type");
    check(cancelled.target == hero, "cancel targeted the generated Canvas node");
}

void test_surface_paints_into_generated_box() {
    demo::CanvasPage page;
    Node root(901);
    page.build(root);
    // Layout is the app's own pass; paint needs only bounds. Give every node a box in tree
    // order so the hero's border box is known exactly.
    root.set_bounds({0, 0, 400, 400});
    const Node* hero = find_by_id(root, "hero");
    check(hero != nullptr, "the hero box exists");
    if (hero == nullptr) {
        return;
    }
    const_cast<Node&>(*hero).set_bounds({20, 30, 320, 180});

    canvas::CanvasHost host;
    Marker surface;
    check(host.register_surface_by_id(surface, root, "hero"),
          "the surface registers into the generated box by id");
    check(host.surface(*hero) == &surface, "the host resolves the hero surface");

    CountingStyles styles;
    styles.set(root.id(), styled({{"background-color", "#101010"}}));
    styles.set(hero->id(), styled({{"background-color", "#202020"}}));

    PaintContext context;
    context.node_hook = &host;
    RecordingSink sink;
    (void)paint_scene(root, styles, sink, context);
    check(surface.draws == 1, "the surface drew once, in its generated node's slot");
    check(same_rect(surface.last_bounds, Rect{20.0f, 30.0f, 320.0f, 180.0f}),
          "the draw bounds are the hero border box");

    // The settled-surface contract on the generated box: a tick that owes nothing dirties
    // nothing, and advance() through the TickHost route agrees.
    clear_all(root);
    tessera::runtime::ManualClock clock;
    clock.advance(0.016);
    const canvas::CanvasHostTick tick = host.tick(clock.now_seconds());
    check(tick.advanced == 0 && tick.damaged == 0,
          "a non-ticking surface on a generated Canvas is never advanced or dirtied");
    check(!host.advance(0.016), "the TickHost advance agrees: nothing owes a frame");

    host.detach(*hero);
    check(!surface.attached(), "detach before the page node goes away");
}

} // namespace

int main() {
    test_generated_canvas_box();
    test_pointer_cancel_fires_generated_binding();
    test_surface_paints_into_generated_box();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::err() << "codegen canvas tsx tests passed\n";
    return 0;
}
