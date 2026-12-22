// SPDX-License-Identifier: MIT
//
// Raw pinch and rotate for custom elements (issue #1861, custom-elements spec section 8): a
// two-pointer touch stream through `InputPump` reaches `on_gesture` only for the declared input,
// with element-local midpoint, cumulative scale/rotation and phases; `prevent_default` keeps an
// ancestor zoomable `Scroll` from zooming; `touch-action` without pinch-zoom delivers nothing.

#include "custom_element_input_test_support.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <cmath>
#include <memory>
#include <vector>

namespace {

using namespace custom_element_input_test;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;

class GestureElement final : public element::CustomElement {
public:
    std::vector<element::ElementGestureEvent> gestures;
    int pointer_events = 0;
    bool prevent_default = false;

    std::expected<void, tessera::ui::boundary::Error>
    on_attach(element::CustomElementContext&) override {
        return {};
    }
    std::expected<void, tessera::ui::boundary::Error>
    on_update(const element::CustomElementUpdate&) override {
        return {};
    }
    std::expected<void, tessera::ui::boundary::Error>
    on_resize(tessera::rendering::rhi::Extent2D) override {
        return {};
    }
    element::EventResult on_event(const element::ElementEvent&,
                                  element::CustomEventDispatch&) override {
        ++pointer_events;
        return element::EventResult::Ignored;
    }
    element::EventResult on_gesture(const element::ElementGestureEvent& event,
                                    element::CustomEventDispatch& dispatch) override {
        gestures.push_back(event);
        if (prevent_default) {
            dispatch.prevent_default();
        }
        return element::EventResult::Handled;
    }
    std::expected<void, tessera::ui::boundary::Error>
    on_render(element::CustomElementRenderContext&) override {
        return {};
    }
    void on_detach() override {}
};

GestureElement* g_element = nullptr;

std::unique_ptr<element::CustomElement> make_gesture_element() {
    auto created = std::make_unique<GestureElement>();
    g_element = created.get();
    return created;
}

// Root (200x200) > zoomable scroll (10,10 150x150) > element (20,20 100x100).
struct Fixture {
    explicit Fixture(std::vector<element::InputKind> input) {
        root.set_bounds({0, 0, 200, 200});
        scroll = &root.add_child(std::make_unique<ui::Node>(2));
        scroll->set_bounds({10, 10, 150, 150});
        scroll->set_scrollable_y(true);
        scroll->set_content_size(150.0f, 400.0f);
        scroll->set_zoomable(true);
        pad = &scroll->add_child(std::make_unique<ui::Node>(3));
        pad->set_bounds({20, 20, 100, 100});

        registry.register_element("Pad", &make_gesture_element);
        manifest = input_manifest();
        manifest.input = std::move(input);
        element::FrameInfo info;
        info.frame_index = 9;
        ok = bridge.register_element(*pad, registry, manifest, full_props(), info).has_value();
        pump.enable_gestures();
    }

    ~Fixture() {
        (void)bridge.detach(*pad);
    }

    void touch(ui::InputEventType type, std::uint32_t id, float x, float y) {
        now += 0.016;
        ui::InputEvent event;
        event.type = type;
        event.pointer_id = id;
        event.x = x;
        event.y = y;
        event.timestamp_s = now;
        event.pointer_kind = ui::PointerKind::Touch;
        event.is_primary = id == 1;
        (void)pump.queue().push(event);
        (void)pump.pump(root, loop);
    }

    // Two fingers 40 px apart around (80,80), spread to 80 px, then lifted.
    void pinch() {
        touch(ui::InputEventType::PointerDown, 1, 60, 80);
        touch(ui::InputEventType::PointerDown, 2, 100, 80);
        touch(ui::InputEventType::PointerMove, 1, 50, 80);
        touch(ui::InputEventType::PointerMove, 2, 110, 80);
        touch(ui::InputEventType::PointerMove, 1, 40, 80);
        touch(ui::InputEventType::PointerMove, 2, 120, 80);
        touch(ui::InputEventType::PointerUp, 1, 40, 80);
        touch(ui::InputEventType::PointerUp, 2, 120, 80);
    }

    [[nodiscard]] int count(ui::GestureKind kind) const {
        int total = 0;
        for (const auto& gesture : g_element->gestures) {
            total += gesture.kind == kind ? 1 : 0;
        }
        return total;
    }

    ui::Node root{1};
    ui::Node* scroll = nullptr;
    ui::Node* pad = nullptr;
    element::ElementRegistry registry;
    element::ElementManifest manifest;
    element::ElementSceneHost bridge;
    ManualClock clock;
    RuntimeLoop loop{clock};
    ui::InputPump pump;
    double now = 0.0;
    bool ok = false;
};

void test_pinch_reaches_declared_element() {
    note_case("a pinch reaches on_gesture node-local with cumulative scale and phases");
    Fixture fix({element::InputKind::Pinch});
    expect(fix.ok, "register ok");
    g_element->prevent_default = true; // no ancestor zoom, so local coordinates stay put
    fix.pinch();
    const auto& gestures = g_element->gestures;
    expect(fix.count(ui::GestureKind::Pinch) == static_cast<int>(gestures.size()),
           "only pinch arrives when only pinch is declared");
    expect(gestures.size() >= 2, "began and ended at least");
    if (gestures.size() < 2) {
        return;
    }
    expect(gestures.front().phase == ui::GesturePhase::Began, "first phase is began");
    expect(gestures.back().phase == ui::GesturePhase::Ended, "last phase is ended");
    expect(near(gestures.back().scale, 2.0), "scale is cumulative: 80px over 40px");
    // Midpoint (80,80) on screen; the element's origin is (30,30).
    expect(near(gestures.back().local_x, 50.0) && near(gestures.back().local_y, 50.0),
           "midpoint is element-local");
    expect(gestures.back().frame.frame_index == 9, "frame comes from the last update");
    expect(g_element->pointer_events == 0, "no pointer input was declared");
}

void test_undeclared_gets_nothing() {
    note_case("an element without pinch/rotate input gets no gesture");
    Fixture fix({element::InputKind::Pointer});
    expect(fix.ok, "register ok");
    fix.pinch();
    expect(g_element->gestures.empty(), "no gesture without the declared input");
    expect(g_element->pointer_events > 0, "pointer input still flows");
    expect(fix.scroll->zoom() > 1.0f, "the ancestor zooms as usual");
}

void test_rotate_is_a_separate_category() {
    note_case("rotate reports the angle and is separate from pinch");
    Fixture fix({element::InputKind::Rotate});
    expect(fix.ok, "register ok");
    fix.touch(ui::InputEventType::PointerDown, 1, 60, 80);
    fix.touch(ui::InputEventType::PointerDown, 2, 100, 80);
    fix.touch(ui::InputEventType::PointerMove, 1, 80, 60);
    fix.touch(ui::InputEventType::PointerMove, 2, 80, 100);
    fix.touch(ui::InputEventType::PointerUp, 1, 80, 60);
    fix.touch(ui::InputEventType::PointerUp, 2, 80, 100);
    expect(!g_element->gestures.empty() &&
               fix.count(ui::GestureKind::Rotate) == static_cast<int>(g_element->gestures.size()),
           "only rotate arrives");
    if (!g_element->gestures.empty()) {
        expect(std::fabs(std::fabs(g_element->gestures.back().rotation) - 1.5708f) < 0.01f,
               "a quarter turn");
    }
}

void test_prevent_default_keeps_the_scroll_still() {
    note_case("prevent_default in on_gesture keeps the ancestor Scroll from zooming");
    Fixture fix({element::InputKind::Pinch});
    expect(fix.ok, "register ok");
    g_element->prevent_default = true;
    fix.pinch();
    expect(!g_element->gestures.empty(), "the element saw the pinch");
    expect(near(fix.scroll->zoom(), 1.0), "the ancestor did not zoom");
    expect(fix.bridge.last_default_prevented(*fix.pad), "the outcome is recorded");
}

} // namespace

int main() {
    test_pinch_reaches_declared_element();
    test_undeclared_gets_nothing();
    test_rotate_is_a_separate_category();
    test_prevent_default_keeps_the_scroll_still();
    return g_failures == 0 ? 0 : 1;
}
