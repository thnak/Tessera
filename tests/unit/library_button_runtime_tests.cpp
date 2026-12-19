// SPDX-License-Identifier: MIT

// Headless interaction test of the library Button (issue #239, ADR-047 item 10): the generated
// `ButtonDemo` instantiates `<Button>` four times (enabled, disabled, small danger alias, loading
// destructive large), and keyboard and pointer input through the real `InputRouter` reach the
// caller's `onPress`. The loading Button blocks exactly like a disabled one, shows a Spinner and
// reports `aria-busy`, and its load start/stop edges announce through the router's host services.
// No GPU, no clock.

#include "ButtonDemo.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/accessibility/announcement_queue.hpp"
#include "tessera/ui/behavior/host_services.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;
namespace key = tessera::ui::key;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void collect_buttons(ui::Node& node, std::vector<ui::Node*>& out) {
    if (node.focusable() && node.role() == "button") {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        collect_buttons(*child, out);
    }
}

// Every ancestor covers the window at the origin, so a Button's bounds are window coordinates.
void cover_window(ui::Node& node) {
    node.set_bounds({0, 0, 400, 200});
    for (const auto& child : node.children()) {
        cover_window(*child);
    }
}

ui::InputEvent keyboard(ui::InputEventType type, ui::KeyCode code) {
    ui::InputEvent event;
    event.type = type;
    event.key = code;
    return event;
}

ui::InputEvent pointer(ui::InputEventType type, float x, float y) {
    ui::InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.pointer_id = 1;
    event.pointer_kind = ui::PointerKind::Mouse;
    event.button = ui::PointerButton::Left;
    event.is_primary = true;
    return event;
}

bool has_class(const ui::Node& node, const std::string& name) {
    const std::string classes = " " + std::string(node.class_name()) + " ";
    return classes.find(" " + name + " ") != std::string::npos;
}

std::string aria(const ui::Node& node, std::string_view name) {
    for (const ui::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == name) {
            return std::string(attribute.value);
        }
    }
    return "<absent>";
}

void collect_class(const ui::Node& node, const std::string& name,
                   std::vector<const ui::Node*>& out) {
    if (has_class(node, name)) {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        collect_class(*child, name, out);
    }
}

bool contains(const ui::Node& node, const ui::Node* target) {
    if (&node == target) {
        return true;
    }
    for (const auto& child : node.children()) {
        if (contains(*child, target)) {
            return true;
        }
    }
    return false;
}

struct Fixture {
    Fixture() {
        // The host supplies the announcement queue the Buttons' `useAnnounce` behaviors announce
        // through (Button.md AR4); without it they would stay silent and untestable.
        host_services.announcements = &announcements;
        router.set_host_services(&host_services);
        demo.build(root);
        demo.apply_props();
        collect_buttons(root, buttons);
        cover_window(root);
        float y = 10.0f;
        for (ui::Node* button : buttons) {
            // The Component host wraps the Button's root; both cover exactly the Button, so a hit
            // test at a Button's center finds that Button and no other.
            if (ui::Node* host = button->parent()) {
                host->set_bounds({10, y, 120, 32});
            }
            button->set_bounds({0, 0, 120, 32});
            for (const auto& child : button->children()) {
                child->set_bounds({0, 0, 120, 32});
                for (const auto& grandchild : child->children()) {
                    grandchild->set_bounds({0, 0, 120, 32});
                }
            }
            y += 40.0f;
        }
        router.focus_manager().set_root(root);
        // The owner's half of the behavior seam (issue #1183): the Buttons use `usePressFeedback`,
        // which the parent forwards to every child; without this call they stay inert.
        demo.attach_behaviors(router);
    }

    ~Fixture() {
        demo.detach_behaviors();
    }

    // One input dispatch followed by the refresh a window's input hook runs after each batch.
    void send(const ui::InputEvent& event) {
        router.dispatch(root, event);
        demo.refresh_behaviors();
    }

    ui::Node root{1000};
    button_demo::ButtonDemo demo;
    std::vector<ui::Node*> buttons;
    ui::InputRouter router;
    ui::accessibility::AnnouncementQueue announcements;
    ui::behavior::Services host_services;
};

} // namespace

int main() {
    Fixture fixture;
    check(fixture.buttons.size() == 4, "four Buttons are focusable `button` nodes");
    // Instances of one component own distinct NodeIds (issue #295), or focus and input would
    // resolve to the first Button.
    bool distinct_ids = fixture.buttons.size() == 4;
    for (std::size_t i = 0; distinct_ids && i < fixture.buttons.size(); ++i) {
        for (std::size_t j = i + 1; j < fixture.buttons.size(); ++j) {
            distinct_ids = distinct_ids && fixture.buttons[i]->id() != fixture.buttons[j]->id();
        }
    }
    check(distinct_ids, "each Button instance has its own NodeId");
    if (fixture.buttons.size() != 4) {
        return 1;
    }
    ui::Node& enabled = *fixture.buttons[0];
    ui::Node& disabled = *fixture.buttons[1];
    ui::Node& danger = *fixture.buttons[2];
    ui::Node& loading_button = *fixture.buttons[3];
    auto& demo = fixture.demo;
    auto& router = fixture.router;

    // Keyboard: Enter on the focused enabled Button calls onPress once.
    router.focus_manager().request_focus(&enabled);
    fixture.send(keyboard(ui::InputEventType::KeyDown, key::kEnter));
    check(demo.count() == 1, "Enter activates the enabled Button");
    check(demo.child_2().beh_press_pressed(), "Enter presses it");
    fixture.send(keyboard(ui::InputEventType::KeyUp, key::kEnter));
    check(!demo.child_2().beh_press_pressed(), "releasing the key releases it");

    // Space activates on key up, like a native button.
    fixture.send(keyboard(ui::InputEventType::KeyDown, key::kSpace));
    fixture.send(keyboard(ui::InputEventType::KeyUp, key::kSpace));
    check(demo.count() == 2, "Space activates the enabled Button");

    // Disabled: neither key nor pointer reaches onPress, and it never shows as pressed.
    router.focus_manager().request_focus(&disabled);
    fixture.send(keyboard(ui::InputEventType::KeyDown, key::kEnter));
    fixture.send(keyboard(ui::InputEventType::KeyUp, key::kEnter));
    fixture.send(pointer(ui::InputEventType::PointerDown, 20, 60));
    fixture.send(pointer(ui::InputEventType::PointerUp, 20, 60));
    check(demo.count() == 2, "a disabled Button never calls onPress");
    check(!demo.child_4().beh_press_pressed(), "a disabled Button is never pressed");

    // Pointer: press and release on the small danger Button.
    fixture.send(pointer(ui::InputEventType::PointerDown, 20, 100));
    check(demo.child_6().beh_press_pressed(), "pointer down presses the danger Button");
    // The label is the hit target; the behavior watches the Button's own node and the stylesheet
    // styles the press through `:active` (set on the target chain).
    check(ui::style::has_state(danger.pseudo_state(), ui::style::PseudoState::Active),
          "pointer down makes the danger Button :active");
    fixture.send(pointer(ui::InputEventType::PointerUp, 20, 100));
    check(!demo.child_6().beh_press_pressed(), "pointer up releases the danger Button");
    check(demo.count() == 12, "a pointer click calls onPress (+10)");
    check(!ui::style::has_state(danger.pseudo_state(), ui::style::PseudoState::Active),
          "pointer up clears :active");

    // Pointer leaving cancels the press without activating.
    fixture.send(pointer(ui::InputEventType::PointerDown, 20, 20));
    fixture.send(pointer(ui::InputEventType::PointerMove, 300, 150));
    fixture.send(pointer(ui::InputEventType::PointerUp, 300, 150));
    check(demo.count() == 12, "leaving before release does not activate");
    check(!demo.child_2().beh_press_pressed(), "leaving before release clears the press");
    check(!ui::style::has_state(enabled.pseudo_state(), ui::style::PseudoState::Active),
          "leaving clears :active");

    // Accessibility contract on the nodes.
    check(enabled.role() == "button" && enabled.focusable(), "the Button is a focusable button");
    check(has_class(enabled, "tbtn") && has_class(enabled, "tbtn-primary") &&
              has_class(enabled, "tbtn-md"),
          "the enabled Button carries its variant and size classes: " +
              std::string(enabled.class_name()));
    check(has_class(disabled, "tbtn-disabled"), "the disabled Button carries tbtn-disabled");
    // The deprecated `danger` variant normalizes to `destructive` but keeps working (spec AV1).
    check(has_class(danger, "tbtn-destructive") && has_class(danger, "tbtn-sm") &&
              !has_class(danger, "tbtn-danger"),
          "the danger alias styles as destructive: " + std::string(danger.class_name()));

    // Pending (FR6, ORD1, AR4): the loading Button draws a Spinner over transparent-but-present
    // content, reports aria-busy, carries the destructive and large classes, and never activates.
    check(loading_button.role() == "button" && loading_button.focusable(),
          "the loading Button is a focusable button");
    check(has_class(loading_button, "tbtn-loading") &&
              has_class(loading_button, "tbtn-destructive") &&
              has_class(loading_button, "tbtn-lg") && !has_class(loading_button, "tbtn-disabled"),
          "the loading Button carries its pending, variant and size classes: " +
              std::string(loading_button.class_name()));
    check(aria(loading_button, "aria-busy") == "true", "a loading Button reports aria-busy");
    check(aria(enabled, "aria-busy") == "false", "an enabled Button reports aria-busy=false");
    std::vector<const ui::Node*> content_rows;
    collect_class(loading_button, "tbtn-content-hidden", content_rows);
    check(content_rows.size() == 1, "the loading content row is hidden but present (FR6)");
    std::vector<const ui::Node*> spinners;
    collect_class(loading_button, "tbtn-spinner", spinners);
    check(spinners.size() == 1, "one spinner overlay inside the loading Button");
    std::vector<const ui::Node*> enabled_spinners;
    collect_class(enabled, "tbtn-spinner", enabled_spinners);
    check(enabled_spinners.empty(), "no spinner overlay inside an enabled Button");
    std::vector<const ui::Node*> progressbars;
    collect_class(loading_button, "tspn", progressbars);
    check(progressbars.size() == 1 && progressbars[0]->role() == "progressbar" &&
              aria(*progressbars[0], "aria-label") == "Loading",
          "the overlay draws the library Spinner");
    check(!spinners.empty() && !progressbars.empty() && contains(*spinners[0], progressbars[0]),
          "the Spinner sits inside the overlay");
    // The outer size is the content's size: the Button box did not grow for the overlay.
    check(loading_button.bounds().width == enabled.bounds().width &&
              loading_button.bounds().height == enabled.bounds().height,
          "loading does not change the outer size (FR6)");

    // Loading blocks activation exactly like disabled: neither key nor pointer reaches onPress,
    // and it never shows as pressed.
    router.focus_manager().request_focus(&loading_button);
    fixture.send(keyboard(ui::InputEventType::KeyDown, key::kEnter));
    fixture.send(keyboard(ui::InputEventType::KeyUp, key::kEnter));
    fixture.send(keyboard(ui::InputEventType::KeyDown, key::kSpace));
    fixture.send(keyboard(ui::InputEventType::KeyUp, key::kSpace));
    fixture.send(pointer(ui::InputEventType::PointerDown, 20, 140));
    fixture.send(pointer(ui::InputEventType::PointerUp, 20, 140));
    check(demo.count() == 12, "a loading Button never calls onPress");
    check(!demo.child_8().beh_press_pressed(), "a loading Button is never pressed");
    check(!has_class(loading_button, "tbtn-pressed"), "a loading Button never shows pressed");

    // ORD1: loading wins over disabled for painting, and both still block. Flip the loading
    // Button's props to disabled+loading and confirm the spinner and busy state survive while
    // activation stays blocked; clearing loading then announces the stop edge (AR4).
    auto& loading_child = demo.child_8();
    loading_child.prop_disabled_ = true;
    loading_child.mark_all_dirty();
    loading_child.flush_update();
    check(has_class(loading_button, "tbtn-loading") && aria(loading_button, "aria-busy") == "true",
          "loading wins over disabled for painting");
    fixture.send(keyboard(ui::InputEventType::KeyDown, key::kEnter));
    fixture.send(keyboard(ui::InputEventType::KeyUp, key::kEnter));
    check(demo.count() == 12, "disabled+loading still never calls onPress");

    loading_child.prop_loading_ = false;
    loading_child.prop_disabled_ = false;
    loading_child.mark_all_dirty();
    loading_child.flush_update();
    check(aria(loading_button, "aria-busy") == "false", "the settled Button clears aria-busy");
    collect_class(loading_button, "tbtn-spinner", enabled_spinners);
    check(enabled_spinners.empty(), "the spinner leaves with the pending state");

    // The announcement queue carries exactly the stop edge: an initially-loading Button announces
    // nothing on mount, and re-renders of the same edge do not repeat themselves.
    std::vector<std::string> announced;
    ui::accessibility::Announcement next;
    while (fixture.announcements.take_next(next)) {
        announced.push_back(next.text);
    }
    std::string heard;
    for (const std::string& text : announced) {
        heard += " [" + text + "]";
    }
    check(announced.size() == 1 && announced[0] == "Saving ready",
          "only the loading stop is announced, politely and once; heard:" + heard);

    // A pointer press on the (non-focusable) overlay cleared focus, as a press on any button
    // label does; the keyboard user tabs back, exactly as before each keyboard block above.
    router.focus_manager().request_focus(&loading_button);
    fixture.send(keyboard(ui::InputEventType::KeyDown, key::kEnter));
    fixture.send(keyboard(ui::InputEventType::KeyUp, key::kEnter));
    check(demo.count() == 1012, "the settled Button activates again");

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "library_button_runtime: ok\n";
    return 0;
}
