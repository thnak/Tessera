// SPDX-License-Identifier: MIT
//
// ContextMenu request synthesis (issue #1327): a secondary-button press asks for the menu at the
// press point before the PointerDown itself is delivered; Shift+F10 and the dedicated Menu key ask
// at the focused node's centre; and a touch long-press claimed by the gesture arena is translated
// by InputPump at the press point. A handler that prevents the default (or marks the event handled)
// suppresses the surviving request. Deterministic: every input carries its own timestamp, and the
// long-press path is driven by the pump's sampled tick, never the wall clock.

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/event_payloads.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool near(float lhs, float rhs) {
    return std::fabs(lhs - rhs) <= 0.001f;
}

void check_near(float actual, float expected, const char* message) {
    if (!near(actual, expected)) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
        ++failures;
    }
}

struct SeenEvent {
    ui::NodeId node = 0;
    ui::EventType type = ui::EventType::PointerMove;
    float x = 0.0f;
    float y = 0.0f;
    ui::PointerButton button = ui::PointerButton::None;
    bool keyboard = false;
    ui::EventPhase phase = ui::EventPhase::Target;
};

// Records the events it chooses to observe and can consume a ContextMenu the way a real handler
// would (prevent_default, or handled).
class Recorder final : public ui::Node {
public:
    Recorder(ui::NodeId id, std::vector<SeenEvent>* log, bool record_pointer_down)
        : ui::Node(id),
          log_(log),
          record_pointer_down_(record_pointer_down) {}

    void on_event(ui::Event& event) override {
        const bool interesting = event.type == ui::EventType::ContextMenu ||
                                 (record_pointer_down_ && event.type == ui::EventType::PointerDown);
        if (interesting) {
            SeenEvent seen;
            seen.node = id();
            seen.type = event.type;
            seen.x = event.x;
            seen.y = event.y;
            seen.button = event.button;
            seen.keyboard = event.keyboard_triggered;
            seen.phase = event.phase;
            log_->push_back(seen);
        }
        if (event.type == ui::EventType::ContextMenu) {
            if (prevent_context_menu) {
                event.prevent_default = true;
            }
            if (handle_context_menu) {
                event.handled = true;
            }
        }
    }

    bool prevent_context_menu = false;
    bool handle_context_menu = false;

private:
    std::vector<SeenEvent>* log_;
    bool record_pointer_down_ = false;
};

// Root is 200x200; the child sits at {20,30,80,60}, so its centre is {60,60} and a press at
// {25,40} is inside it. The child is focusable, which the keyboard cases need.
struct PressScene {
    PressScene() {
        root_owner = std::make_unique<Recorder>(1, &log, true);
        root = root_owner.get();
        root->set_bounds({0, 0, 200, 200});

        auto child_owner = std::make_unique<Recorder>(2, &log, true);
        child = child_owner.get();
        child->set_bounds({20, 30, 80, 60});
        child->set_focusable(true);

        root->add_child(std::move(child_owner));
    }

    std::vector<SeenEvent> log;
    std::unique_ptr<Recorder> root_owner;
    Recorder* root = nullptr;
    Recorder* child = nullptr;
};

ui::InputEvent pointer_down(ui::PointerButton button, float x, float y, double timestamp_s) {
    ui::InputEvent event;
    event.type = ui::InputEventType::PointerDown;
    event.x = x;
    event.y = y;
    event.button = button;
    event.pointer_id = 1;
    event.is_primary = true;
    event.timestamp_s = timestamp_s;
    return event;
}

ui::InputEvent key_down(std::uint32_t key, ui::Modifier modifiers, double timestamp_s) {
    ui::InputEvent event;
    event.type = ui::InputEventType::KeyDown;
    event.key = key;
    event.modifiers = modifiers;
    event.timestamp_s = timestamp_s;
    return event;
}

// The dispatch result's type names the press, not the menu: the menu is an additional request
// reported beside it (`context_menu_requested`). Hold this line while the long-press pump test
// below asserts its own request shape.
void dispatch_context_menu_result_type_is_pointer_down() {
    PressScene scene;
    ui::InputRouter router;
    const ui::InputDispatchResult result =
        router.dispatch(*scene.root, pointer_down(ui::PointerButton::Right, 25.0f, 40.0f, 1.0));
    check(result.type == ui::EventType::PointerDown,
          "a right press still reports its PointerDown type");
    check(result.context_menu_requested, "the right press survives as a menu request");
}

// 1. A right press dispatches ContextMenu before the PointerDown, at the press point.
void right_press_orders_context_menu_before_pointer_down() {
    PressScene scene;
    ui::InputRouter router;
    const ui::InputDispatchResult result =
        router.dispatch(*scene.root, pointer_down(ui::PointerButton::Right, 25.0f, 40.0f, 1.0));

    check(result.dispatched, "the right press dispatches");
    check(result.target == scene.child, "the press targets the hit child");
    check(result.context_menu_requested, "an unhandled right press requests the menu");
    check(result.context_menu_target == scene.child, "the request names the press target");
    check(!result.context_menu_keyboard, "a pointer request is not a keyboard request");

    const std::size_t menu_at_pointer_down = static_cast<std::size_t>(-1);
    std::size_t menu_index = menu_at_pointer_down;
    std::size_t down_index = menu_at_pointer_down;
    for (std::size_t i = 0; i < scene.log.size(); ++i) {
        if (scene.log[i].node == 2 && scene.log[i].phase == ui::EventPhase::Target) {
            if (scene.log[i].type == ui::EventType::ContextMenu &&
                menu_index == menu_at_pointer_down) {
                menu_index = i;
            }
            if (scene.log[i].type == ui::EventType::PointerDown &&
                down_index == menu_at_pointer_down) {
                down_index = i;
            }
        }
    }
    check(menu_index != menu_at_pointer_down && down_index != menu_at_pointer_down,
          "both the menu and the press reach the target");
    check(menu_index < down_index, "the ContextMenu is delivered before the PointerDown");
    if (menu_index != menu_at_pointer_down) {
        check_near(scene.log[menu_index].x, 25.0f, "the menu carries the press x");
        check_near(scene.log[menu_index].y, 40.0f, "the menu carries the press y");
        check(scene.log[menu_index].button == ui::PointerButton::Right,
              "the menu carries the right button");
        check(!scene.log[menu_index].keyboard, "the pointer menu is not keyboard-triggered");
    }
}

// 2. prevent_default and handled each suppress the surviving request; the press itself still lands.
void suppression_suppresses_the_request_but_not_the_press() {
    {
        PressScene scene;
        scene.child->prevent_context_menu = true;
        ui::InputRouter router;
        const ui::InputDispatchResult result =
            router.dispatch(*scene.root, pointer_down(ui::PointerButton::Right, 25.0f, 40.0f, 1.0));
        check(result.dispatched, "a prevented press still dispatches the PointerDown");
        check(result.target == scene.child, "a prevented press still targets the child");
        check(!result.context_menu_requested, "prevent_default suppresses the menu request");
        check(result.context_menu_target == nullptr, "a prevented request names no target");
    }
    {
        PressScene scene;
        scene.child->handle_context_menu = true;
        ui::InputRouter router;
        const ui::InputDispatchResult result =
            router.dispatch(*scene.root, pointer_down(ui::PointerButton::Right, 25.0f, 40.0f, 1.0));
        check(!result.context_menu_requested, "marking handled suppresses the menu request");
        check(result.context_menu_target == nullptr, "a handled request names no target");
    }
}

// 3. The request bubbles: the parent sees it in bubble phase after the child's target phase.
void context_menu_bubbles_to_the_parent() {
    PressScene scene;
    ui::InputRouter router;
    (void)router.dispatch(*scene.root, pointer_down(ui::PointerButton::Right, 25.0f, 40.0f, 1.0));

    bool saw_target = false;
    bool saw_parent_bubble = false;
    std::size_t target_index = static_cast<std::size_t>(-1);
    std::size_t bubble_index = static_cast<std::size_t>(-1);
    for (std::size_t i = 0; i < scene.log.size(); ++i) {
        const SeenEvent& seen = scene.log[i];
        if (seen.type != ui::EventType::ContextMenu) {
            continue;
        }
        if (seen.node == 2 && seen.phase == ui::EventPhase::Target &&
            target_index == bubble_index) {
            target_index = i;
            saw_target = true;
        }
        if (seen.node == 1 && seen.phase == ui::EventPhase::Bubble) {
            bubble_index = i;
            saw_parent_bubble = true;
        }
    }
    check(saw_target, "the child is the ContextMenu target");
    check(saw_parent_bubble, "the parent sees the ContextMenu bubble");
    check(target_index < bubble_index, "the target phase precedes the parent bubble");
}

// Gives `router` the scene root its FocusManager resolves focus against, then focuses the child.
void focus_child(ui::InputRouter& router, PressScene& scene) {
    router.focus_manager().set_root(*scene.root);
    check(router.focus_manager().request_focus(scene.child), "the child takes focus");
}

// 4a. Shift+F10 at the focused node synthesizes a keyboard request at the node centre.
void shift_f10_asks_at_the_focused_centre() {
    PressScene scene;
    ui::InputRouter router;
    focus_child(router, scene);
    const ui::InputDispatchResult result =
        router.dispatch(*scene.root, key_down(ui::key::kF1 + 9, ui::Modifier::Shift, 2.0));

    check(result.context_menu_requested, "Shift+F10 requests the menu");
    check(result.context_menu_target == scene.child, "the request names the focused child");
    check(result.context_menu_keyboard, "Shift+F10 is a keyboard request");
    check(result.type == ui::EventType::ContextMenu,
          "the keyboard request reports the ContextMenu type");

    bool saw_centre = false;
    for (const SeenEvent& seen : scene.log) {
        if (seen.type == ui::EventType::ContextMenu && seen.node == 2 &&
            seen.phase == ui::EventPhase::Target && seen.keyboard && near(seen.x, 60.0f) &&
            near(seen.y, 60.0f)) {
            saw_centre = true;
        }
    }
    check(saw_centre, "the keyboard menu arrives keyboard-triggered at the node centre");
}

// 4b. Plain F10 (no Shift) does not synthesize; the Menu key does.
void plain_f10_does_not_and_menu_key_does() {
    {
        PressScene scene;
        ui::InputRouter router;
        focus_child(router, scene);
        const ui::InputDispatchResult result =
            router.dispatch(*scene.root, key_down(ui::key::kF1 + 9, ui::Modifier::None, 2.0));
        check(!result.context_menu_requested, "plain F10 asks for nothing");
        check(result.context_menu_target == nullptr, "plain F10 names no menu target");
        check(!result.context_menu_keyboard, "plain F10 is not a keyboard menu request");
        bool saw_menu = false;
        for (const SeenEvent& seen : scene.log) {
            saw_menu = saw_menu || seen.type == ui::EventType::ContextMenu;
        }
        check(!saw_menu, "plain F10 dispatches no ContextMenu event");
    }
    {
        PressScene scene;
        ui::InputRouter router;
        focus_child(router, scene);
        const ui::InputDispatchResult result =
            router.dispatch(*scene.root, key_down(ui::key::kMenu, ui::Modifier::None, 3.0));
        check(result.context_menu_requested, "the Menu key requests the menu");
        check(result.context_menu_target == scene.child, "the Menu key names the focused child");
        check(result.context_menu_keyboard, "the Menu key is a keyboard request");
    }
}

// 5. A left press does not synthesize a menu request.
void left_press_does_not_synthesize() {
    PressScene scene;
    ui::InputRouter router;
    const ui::InputDispatchResult result =
        router.dispatch(*scene.root, pointer_down(ui::PointerButton::Left, 25.0f, 40.0f, 1.0));
    check(result.dispatched, "the left press dispatches");
    check(!result.context_menu_requested, "a left press requests no menu");
    check(result.context_menu_target == nullptr, "a left press names no menu target");
    bool saw_menu = false;
    for (const SeenEvent& seen : scene.log) {
        saw_menu = saw_menu || seen.type == ui::EventType::ContextMenu;
    }
    check(!saw_menu, "a left press dispatches no ContextMenu event");
}

struct MenuHookLog {
    int calls = 0;
    ui::Node* target = nullptr;
    bool keyboard = true;
    ui::EventType type = ui::EventType::PointerMove;
};

void record_menu_hook(void* user, ui::Node&, const ui::InputDispatchResult& result) {
    auto* log = static_cast<MenuHookLog*>(user);
    ++log->calls;
    log->target = result.context_menu_target;
    log->keyboard = result.context_menu_keyboard;
    log->type = result.type;
}

ui::InputEvent touch_down(float x, float y, double timestamp_s) {
    ui::InputEvent event;
    event.type = ui::InputEventType::PointerDown;
    event.x = x;
    event.y = y;
    event.pointer_id = 7;
    event.pointer_kind = ui::PointerKind::Touch;
    event.is_primary = true;
    event.timestamp_s = timestamp_s;
    return event;
}

ui::InputEvent touch_up(float x, float y, double timestamp_s) {
    ui::InputEvent event = touch_down(x, y, timestamp_s);
    event.type = ui::InputEventType::PointerUp;
    return event;
}

ui::InputEvent touch_move(float x, float y, double timestamp_s) {
    ui::InputEvent event = touch_down(x, y, timestamp_s);
    event.type = ui::InputEventType::PointerMove;
    return event;
}

// 6. Long-press through InputPump: the press is fed by pump (the arena has no scene knowledge, so
//    the translation runs where the batch is consumed, not on a bare tick); a held touch past
//    long_press_ms produces exactly one surviving request, and a short tap produces none.
void long_press_through_the_pump_requests_once() {
    PressScene scene;
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    ui::InputPump pump;
    ui::GestureConfig config;
    config.long_press_ms = 500.0f;
    pump.enable_gestures(config);
    MenuHookLog hook;
    pump.set_context_menu_hook(&record_menu_hook, &hook);

    const auto feed = [&pump, &loop, &scene](const ui::InputEvent& event) {
        pump.queue().push(event);
        (void)pump.pump(*scene.root, loop);
    };

    // A short tap: down and up well inside the long-press window.
    feed(touch_down(25.0f, 40.0f, 0.0));
    feed(touch_up(25.0f, 40.0f, 0.05));
    check(hook.calls == 0, "a short tap asks for no menu");

    // A held touch: the release itself observes the elapsed time and the arena claims the long
    // press, which the pump translates at the press point.
    feed(touch_down(25.0f, 40.0f, 1.0));
    feed(touch_move(25.0f, 40.0f, 1.6));
    feed(touch_up(25.0f, 40.0f, 1.6));
    check(hook.calls == 1, "a held touch asks for exactly one menu");
    check(hook.target == scene.child, "the long-press menu names the press target");
    check(!hook.keyboard, "a long-press menu is not a keyboard request");
    check(hook.type == ui::EventType::ContextMenu, "the long-press request is a ContextMenu");

    bool saw_press_point = false;
    for (const SeenEvent& seen : scene.log) {
        if (seen.type == ui::EventType::ContextMenu && seen.node == 2 &&
            seen.phase == ui::EventPhase::Target && near(seen.x, 25.0f) && near(seen.y, 40.0f)) {
            saw_press_point = true;
        }
    }
    check(saw_press_point, "the long-press menu arrives at the press point");
}

} // namespace

int main() {
    dispatch_context_menu_result_type_is_pointer_down();
    right_press_orders_context_menu_before_pointer_down();
    suppression_suppresses_the_request_but_not_the_press();
    context_menu_bubbles_to_the_parent();
    shift_f10_asks_at_the_focused_centre();
    plain_f10_does_not_and_menu_key_does();
    left_press_does_not_synthesize();
    long_press_through_the_pump_requests_once();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "context_menu_dispatch: ok\n";
    return 0;
}
