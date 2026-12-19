// SPDX-License-Identifier: MIT
//
// CSS `touch-action` consumption (stylesheet-v1 section 11): the computed value is parsed into a
// direction mask, copied onto the scene node by the interaction style sync, and honoured by the
// InputPump when a drag starts a scroll pan or a two-pointer pinch/rotate begins.
//
// The pump tests drive the public seam only: a normalized pointer script through InputPump with the
// built-in gesture arena enabled, then the scroll offset and the delivered gesture events are the
// assertions. Timestamps are slow enough for the built-in Swipe recognizer to stay below its claim
// velocity, so the Drag recognizer is deterministic.

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/gesture.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/style/layout/touch_action.hpp"
#include "tessera/ui/style_apply/interaction_style_sync.hpp"

#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::GestureEvent;
using tessera::ui::GestureKind;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputPump;
using tessera::ui::Node;
using tessera::ui::PointerKind;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::kTouchActionAuto;
using tessera::ui::style::parse_touch_action;
using tessera::ui::style::touch_action_allows_horizontal;
using tessera::ui::style::touch_action_allows_pinch;
using tessera::ui::style::touch_action_allows_vertical;
using tessera::ui::style::TouchAction;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "touch_action: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs) {
    return std::fabs(lhs - rhs) <= 0.001f;
}

// --- Parsing -----------------------------------------------------------------------------------

bool parse_maps_keywords() {
    const auto auto_mask = parse_touch_action("auto");
    if (!expect(auto_mask == kTouchActionAuto, "auto is every direction") ||
        !expect(touch_action_allows_horizontal(auto_mask, true), "auto allows right") ||
        !expect(touch_action_allows_horizontal(auto_mask, false), "auto allows left") ||
        !expect(touch_action_allows_vertical(auto_mask, true), "auto allows down") ||
        !expect(touch_action_allows_pinch(auto_mask), "auto allows pinch")) {
        return false;
    }
    const auto none = parse_touch_action("  NONE ");
    if (!expect(none == TouchAction::None, "none is empty and case-insensitive") ||
        !expect(!touch_action_allows_horizontal(none, false), "none refuses horizontal") ||
        !expect(!touch_action_allows_vertical(none, false), "none refuses vertical") ||
        !expect(!touch_action_allows_pinch(none), "none refuses pinch")) {
        return false;
    }
    const auto pan_x = parse_touch_action("pan-x");
    if (!expect(touch_action_allows_horizontal(pan_x, true), "pan-x allows right") ||
        !expect(touch_action_allows_horizontal(pan_x, false), "pan-x allows left") ||
        !expect(!touch_action_allows_vertical(pan_x, true), "pan-x refuses vertical")) {
        return false;
    }
    const auto pan_y = parse_touch_action("pan-y");
    if (!expect(touch_action_allows_vertical(pan_y, true), "pan-y allows down") ||
        !expect(!touch_action_allows_horizontal(pan_y, true), "pan-y refuses horizontal")) {
        return false;
    }
    const auto pan_left = parse_touch_action("pan-left");
    if (!expect(touch_action_allows_horizontal(pan_left, false), "pan-left allows left") ||
        !expect(!touch_action_allows_horizontal(pan_left, true), "pan-left refuses right")) {
        return false;
    }
    const auto pan_down = parse_touch_action("pan-down");
    if (!expect(touch_action_allows_vertical(pan_down, true), "pan-down allows down") ||
        !expect(!touch_action_allows_vertical(pan_down, false), "pan-down refuses up")) {
        return false;
    }
    const auto manipulation = parse_touch_action("manipulation");
    if (!expect(touch_action_allows_horizontal(manipulation, true), "manipulation pans") ||
        !expect(!touch_action_allows_pinch(manipulation),
                "manipulation does not include pinch-zoom")) {
        return false;
    }
    const auto combined = parse_touch_action("pan-x pan-y pinch-zoom");
    if (!expect(touch_action_allows_horizontal(combined, true), "combination allows pan-x") ||
        !expect(touch_action_allows_vertical(combined, false), "combination allows pan-y") ||
        !expect(touch_action_allows_pinch(combined), "combination allows pinch")) {
        return false;
    }
    // An unsupported form resolves to `auto`, never to `none` (never silently block a gesture).
    return expect(parse_touch_action("banana") == kTouchActionAuto,
                  "an unrecognised value falls back to auto");
}

// --- Computed style -> node --------------------------------------------------------------------

struct StubStyles {
    std::map<const Node*, std::string_view> touch_action;
    ComputedStyle scratch;

    void set(const Node& node, std::string_view value) {
        touch_action[&node] = value;
    }
};

const ComputedStyle& stub_compute(void* context, const Node& node) {
    StubStyles& styles = *static_cast<StubStyles*>(context);
    ComputedStyle& style = styles.scratch;
    style = ComputedStyle{};
    const auto found = styles.touch_action.find(&node);
    if (found != styles.touch_action.end()) {
        style.set("touch-action", std::string(found->second));
    }
    return style;
}

bool style_sync_copies_the_mask() {
    Node root(1);
    root.set_bounds({0, 0, 100, 100});
    auto child_owner = std::make_unique<Node>(2);
    Node* const child = child_owner.get();
    child->set_bounds({0, 0, 50, 50});
    root.add_child(std::move(child_owner));

    StubStyles styles;
    styles.set(*child, "pan-y");
    const auto result =
        tessera::ui::style_apply::sync_interaction_style(root, &stub_compute, &styles);
    if (!expect(result.changed_touch_action == 1, "one node changed touch-action") ||
        !expect(child->touch_action() == TouchAction::PanY, "child stores pan-y") ||
        !expect(root.touch_action() == kTouchActionAuto, "root keeps the initial auto")) {
        return false;
    }
    // Clearing the declaration restores `auto` and is counted as a change.
    styles.touch_action.clear();
    const auto cleared =
        tessera::ui::style_apply::sync_interaction_style(root, &stub_compute, &styles);
    return expect(cleared.changed_touch_action == 1, "the clear is counted") &&
           expect(child->touch_action() == kTouchActionAuto, "the clear restores auto");
}

// --- Pump: scroll pan gating -------------------------------------------------------------------

struct PanScene {
    PanScene() {
        root.set_bounds({0, 0, 200, 200});
        auto container_owner = std::make_unique<Node>(2);
        container = container_owner.get();
        container->set_bounds({10, 10, 100, 100});
        container->set_scrollable_x(true);
        container->set_scrollable_y(true);
        container->set_content_size(300.0f, 300.0f);
        root.add_child(std::move(container_owner));

        auto child_owner = std::make_unique<Node>(3);
        child = child_owner.get();
        child->set_bounds({10, 10, 20, 20});
        container->add_child(std::move(child_owner));
    }

    Node root{1};
    Node* container = nullptr;
    Node* child = nullptr;
};

struct Harness {
    Harness() {
        pump.enable_gestures();
        pump.set_gesture_callback(&collect, &gestures);
    }

    static void collect(void* user, const GestureEvent& event) {
        static_cast<std::vector<GestureEvent>*>(user)->push_back(event);
    }

    void feed(Node& root, const InputEvent& event) {
        pump.queue().push(event);
        pump.pump(root, loop);
    }

    std::size_t kind_count(GestureKind kind) const {
        std::size_t count = 0;
        for (const GestureEvent& event : gestures) {
            if (event.kind == kind) {
                ++count;
            }
        }
        return count;
    }

    ManualClock clock;
    RuntimeLoop loop{clock};
    InputPump pump;
    std::vector<GestureEvent> gestures;
};

InputEvent pointer(InputEventType type, float x, float y, double timestamp_s,
                   std::uint32_t pointer_id = 1) {
    InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.timestamp_s = timestamp_s;
    event.pointer_id = pointer_id;
    event.pointer_kind = PointerKind::Touch;
    event.is_primary = pointer_id == 1;
    return event;
}

// Drags from (25,25) to (25,5): a vertical upward pan (scroll_y grows).
void vertical_drag(Harness& harness, Node& root) {
    harness.feed(root, pointer(InputEventType::PointerDown, 25.0f, 25.0f, 0.0));
    harness.feed(root, pointer(InputEventType::PointerMove, 25.0f, 15.0f, 0.2));
    harness.feed(root, pointer(InputEventType::PointerMove, 25.0f, 5.0f, 0.4));
    harness.feed(root, pointer(InputEventType::PointerUp, 25.0f, 5.0f, 0.6));
}

// Drags from (25,25) to (5,25): a horizontal leftward pan (scroll_x grows from 0, because the
// content follows the pointer and a rightward drag at offset 0 would clamp).
void horizontal_drag(Harness& harness, Node& root) {
    harness.feed(root, pointer(InputEventType::PointerDown, 25.0f, 25.0f, 0.0));
    harness.feed(root, pointer(InputEventType::PointerMove, 15.0f, 25.0f, 0.2));
    harness.feed(root, pointer(InputEventType::PointerMove, 5.0f, 25.0f, 0.4));
    harness.feed(root, pointer(InputEventType::PointerUp, 5.0f, 25.0f, 0.6));
}

bool auto_and_none() {
    {
        PanScene scene;
        Harness harness;
        vertical_drag(harness, scene.root);
        if (!expect(near(scene.container->scroll_y(), 10.0f), "auto scrolls vertically")) {
            return false;
        }
    }
    {
        PanScene scene;
        Harness harness;
        horizontal_drag(harness, scene.root);
        if (!expect(near(scene.container->scroll_x(), 10.0f), "auto scrolls horizontally")) {
            return false;
        }
    }
    {
        PanScene scene;
        scene.child->set_touch_action(TouchAction::None);
        Harness harness;
        vertical_drag(harness, scene.root);
        if (!expect(near(scene.container->scroll_y(), 0.0f), "none refuses the vertical pan") ||
            !expect(harness.kind_count(GestureKind::Drag) > 0,
                    "the drag still reaches the gesture callback")) {
            return false;
        }
    }
    {
        PanScene scene;
        scene.child->set_touch_action(TouchAction::None);
        Harness harness;
        horizontal_drag(harness, scene.root);
        return expect(near(scene.container->scroll_x(), 0.0f), "none refuses the horizontal pan");
    }
}

bool axis_restrictions() {
    {
        PanScene scene;
        scene.child->set_touch_action(parse_touch_action("pan-y"));
        Harness harness;
        vertical_drag(harness, scene.root);
        if (!expect(near(scene.container->scroll_y(), 10.0f), "pan-y allows the vertical pan")) {
            return false;
        }
    }
    {
        PanScene scene;
        scene.child->set_touch_action(parse_touch_action("pan-y"));
        Harness harness;
        horizontal_drag(harness, scene.root);
        if (!expect(near(scene.container->scroll_x(), 0.0f), "pan-y refuses the horizontal pan")) {
            return false;
        }
    }
    {
        PanScene scene;
        scene.child->set_touch_action(parse_touch_action("pan-x"));
        Harness harness;
        vertical_drag(harness, scene.root);
        if (!expect(near(scene.container->scroll_y(), 0.0f), "pan-x refuses the vertical pan")) {
            return false;
        }
    }
    {
        PanScene scene;
        scene.child->set_touch_action(parse_touch_action("pan-x"));
        Harness harness;
        horizontal_drag(harness, scene.root);
        return expect(near(scene.container->scroll_x(), 10.0f), "pan-x allows the horizontal pan");
    }
}

bool directional_restrictions() {
    {
        PanScene scene;
        tessera::ui::scroll_to(*scene.container, 100.0f, 0.0f);
        // The scrolled content moves off the press point, so the container itself is the hit
        // target; setting the restriction on it keeps the test about the direction, not the hit
        // path.
        scene.container->set_touch_action(parse_touch_action("pan-left"));
        Harness harness;
        harness.feed(scene.root, pointer(InputEventType::PointerDown, 25.0f, 25.0f, 0.0));
        harness.feed(scene.root, pointer(InputEventType::PointerMove, 35.0f, 25.0f, 0.2));
        harness.feed(scene.root, pointer(InputEventType::PointerMove, 45.0f, 25.0f, 0.4));
        if (!expect(near(scene.container->scroll_x(), 100.0f),
                    "pan-left refuses a rightward drag")) {
            return false;
        }
    }
    {
        PanScene scene;
        scene.child->set_touch_action(parse_touch_action("pan-left"));
        Harness harness;
        harness.feed(scene.root, pointer(InputEventType::PointerDown, 25.0f, 25.0f, 0.0));
        harness.feed(scene.root, pointer(InputEventType::PointerMove, 15.0f, 25.0f, 0.2));
        harness.feed(scene.root, pointer(InputEventType::PointerMove, 5.0f, 25.0f, 0.4));
        if (!expect(near(scene.container->scroll_x(), 10.0f), "pan-left allows a leftward drag")) {
            return false;
        }
    }
    {
        PanScene scene;
        scene.child->set_touch_action(parse_touch_action("pan-down"));
        Harness harness;
        vertical_drag(harness, scene.root);
        return expect(near(scene.container->scroll_y(), 0.0f), "pan-down refuses an upward drag");
    }
}

bool ancestor_restriction_applies() {
    PanScene scene;
    scene.child->set_touch_action(parse_touch_action("pan-y"));
    scene.root.set_touch_action(TouchAction::None); // an ancestor refuses every pan
    Harness harness;
    vertical_drag(harness, scene.root);
    return expect(near(scene.container->scroll_y(), 0.0f),
                  "an ancestor touch-action intersects the chain");
}

// --- Pump: pinch gating ------------------------------------------------------------------------

void two_finger_pinch(Harness& harness, Node& root) {
    harness.feed(root, pointer(InputEventType::PointerDown, 25.0f, 25.0f, 0.0, 1));
    harness.feed(root, pointer(InputEventType::PointerDown, 45.0f, 25.0f, 0.1, 2));
    harness.feed(root, pointer(InputEventType::PointerMove, 25.0f, 25.0f, 0.2, 1));
    harness.feed(root, pointer(InputEventType::PointerMove, 70.0f, 25.0f, 0.2, 2));
    harness.feed(root, pointer(InputEventType::PointerUp, 25.0f, 25.0f, 0.4, 1));
    harness.feed(root, pointer(InputEventType::PointerUp, 70.0f, 25.0f, 0.4, 2));
}

bool pinch_restrictions() {
    {
        PanScene scene;
        Harness harness;
        two_finger_pinch(harness, scene.root);
        if (!expect(harness.kind_count(GestureKind::Pinch) > 0, "auto delivers the pinch")) {
            return false;
        }
    }
    {
        PanScene scene;
        scene.child->set_touch_action(parse_touch_action("manipulation"));
        Harness harness;
        two_finger_pinch(harness, scene.root);
        if (!expect(harness.kind_count(GestureKind::Pinch) == 0,
                    "manipulation refuses the pinch") ||
            !expect(harness.kind_count(GestureKind::Rotate) == 0,
                    "manipulation refuses the rotate")) {
            return false;
        }
    }
    {
        PanScene scene;
        scene.child->set_touch_action(parse_touch_action("pan-x pan-y pinch-zoom"));
        Harness harness;
        two_finger_pinch(harness, scene.root);
        return expect(harness.kind_count(GestureKind::Pinch) > 0,
                      "an explicit pinch-zoom token permits it");
    }
}

} // namespace

int main() {
    if (!parse_maps_keywords() || !style_sync_copies_the_mask() || !auto_and_none() ||
        !axis_restrictions() || !directional_restrictions() || !ancestor_restriction_applies() ||
        !pinch_restrictions()) {
        return 1;
    }
    return 0;
}
