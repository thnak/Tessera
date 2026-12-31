// SPDX-License-Identifier: MIT
//
// Back and forward from real input (navigation-v1.md section 10.1): the mouse's side buttons,
// Alt+Left / Alt+Right and the browser keys, driven through the pump, the router and the AppHost.

#include "appfw_navigation_test_support.hpp"
#include "overlay_test_fixture.hpp"
#include "tessera/ui/input_pump.hpp"

namespace {

using namespace overlay_test;
using tessera::app::BackDispatch;
using tessera::ui::InputPump;
using tessera::ui::Modifier;
using tessera::ui::PointerButton;

void check(bool condition, const char* message) {
    expect(condition, message);
}

// A node whose app handler keeps the side buttons for itself.
class Claims final : public tessera::ui::Node {
public:
    using Node::Node;
    void on_event(tessera::ui::Event& event) override {
        if (claim && event.type == tessera::ui::EventType::PointerDown) {
            event.prevent_default = true;
        }
    }
    bool claim = false;
};

struct Window {
    Window() {
        claims = static_cast<Claims*>(&fixture.root.add_child(std::make_unique<Claims>(40)));
        claims->set_element_kind("View");
        claims->set_class_name("box");
        fixture.host->set_update_scheduler(&nav.scheduler);
        fixture.host->attach_input_router(pump.router());
        pump.set_input_filter(
            [](void* user, Node&, const InputEvent& event) {
                return static_cast<tessera::app::AppHost*>(user)->handle_overlay_input(event);
            },
            fixture.host.get());
        fixture.frame(); // the initial route
    }
    void go(const char* path) {
        check(nav.controller.push(path).has_value(), "push");
        fixture.frame();
    }
    void send(const InputEvent& event) {
        pump.queue().push(event);
        pump.pump(fixture.root, fixture.loop);
        fixture.frame();
    }
    // A press and release of one button over the claiming box.
    void click(PointerButton button) {
        const auto bounds = claims->bounds();
        InputEvent event;
        event.type = InputEventType::PointerDown;
        event.x = bounds.x + bounds.width / 2;
        event.y = bounds.y + bounds.height / 2;
        event.button = button;
        send(event);
        event.type = InputEventType::PointerUp;
        send(event);
    }
    void press(tessera::ui::KeyCode code, Modifier modifiers = Modifier::None) {
        InputEvent event;
        event.type = InputEventType::KeyDown;
        event.key = code;
        event.modifiers = modifiers;
        send(event);
        event.type = InputEventType::KeyUp;
        send(event);
    }
    [[nodiscard]] std::string route() const {
        const auto* active = nav.controller.active();
        return active == nullptr ? std::string() : active->route_id;
    }

    nav_test::Harness nav; // outlives the host, which borrows its scheduler
    Fixture fixture;
    InputPump pump;
    Claims* claims = nullptr;
};

void the_side_buttons_walk_the_history() {
    Window w;
    w.go("/orders");
    w.click(PointerButton::Back);
    check(w.route() == "home", "the Back button pops with no wiring by the app");
    check(!w.nav.controller.pending(), "and publishes");
    w.click(PointerButton::Forward);
    check(w.route() == "orders", "the Forward button re-enters");
    w.click(PointerButton::Forward);
    check(w.route() == "orders" && w.nav.controller.depth() == 2, "nothing further forward");
}

void the_keys_walk_the_history() {
    Window w;
    w.go("/orders");
    w.press(key::kArrowLeft, Modifier::Alt);
    check(w.route() == "home", "Alt+Left is back");
    w.press(key::kArrowRight, Modifier::Alt);
    check(w.route() == "orders", "Alt+Right is forward");
    w.press(key::kBrowserBack);
    check(w.route() == "home", "the browser Back key");
    w.press(key::kBrowserForward);
    check(w.route() == "orders", "the browser Forward key");
    w.press(key::kArrowLeft);
    w.press(key::kArrowLeft, Modifier::Alt | Modifier::Control);
    check(w.route() == "orders", "a plain arrow and AltGr do not navigate");
}

void an_overlay_is_dismissed_first_and_alone() {
    Window w;
    w.go("/orders");
    w.fixture.host->open_overlay(spec("menu", OverlayLayer::Overlay, 10));
    w.fixture.frame();
    w.click(PointerButton::Back);
    check(w.fixture.host->overlays().size() == 0, "Back closes the overlay");
    check(w.route() == "orders", "and only the overlay");
    check(w.fixture.host->last_back_dispatch() == BackDispatch::OverlayDismissed, "reported");
}

void an_app_handler_keeps_a_button_with_prevent_default() {
    Window w;
    w.go("/orders");
    w.claims->claim = true;
    w.click(PointerButton::Back);
    check(w.route() == "orders", "preventDefault wins over the history default");
}

void a_new_push_replaces_the_forward_history() {
    Window w;
    w.go("/orders");
    w.click(PointerButton::Back);
    w.go("/orders/42");
    check(!w.nav.controller.can_go_forward(), "a push empties it");
    w.click(PointerButton::Forward);
    check(w.nav.controller.depth() == 2 && w.route() != "orders", "so Forward does nothing");
}

void a_blocker_holds_back_and_forward() {
    Window w;
    w.go("/orders");
    w.nav.controller.set_blocking(true);
    w.click(PointerButton::Back);
    check(w.route() == "orders" && w.nav.controller.held(), "back is held");
    check(w.nav.controller.proceed().has_value() && w.route() == "home", "and proceeds");
    w.fixture.frame();
    w.click(PointerButton::Forward);
    check(w.route() == "home" && w.nav.controller.held(), "forward is held");
    check(w.nav.controller.proceed().has_value() && w.route() == "orders", "and proceeds");
}

void an_app_forward_handler_comes_first() {
    Window w;
    int asked = 0;
    w.fixture.host->set_forward_handler(
        [](void* user) {
            ++*static_cast<int*>(user);
            return true;
        },
        &asked);
    w.go("/orders");
    w.click(PointerButton::Back);
    w.click(PointerButton::Forward);
    check(asked == 1 && w.route() == "home", "the app answered Forward");
}

} // namespace

int main() {
    the_side_buttons_walk_the_history();
    the_keys_walk_the_history();
    an_overlay_is_dismissed_first_and_alone();
    an_app_handler_keeps_a_button_with_prevent_default();
    a_new_push_replaces_the_forward_history();
    a_blocker_holds_back_and_forward();
    an_app_forward_handler_comes_first();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "history_input: ok\n";
    return 0;
}
