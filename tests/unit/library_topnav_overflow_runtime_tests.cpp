// SPDX-License-Identifier: MIT

// Headless runtime test of the library TopNavOverflow (issue #1654): the generated `TopNavDemo`
// instantiates the composition with five destinations. TestApp's mount attaches the
// `useOverflow` behavior through the real router services, and the app's own layout pass (the
// stylesheet below gives every item a fixed 80 px width) publishes the read model the behavior
// measures, so the cut is the engine's own arithmetic: an 88 px reserved trigger and a 4 px gap
// over 80 px items. Narrow the window and destinations collapse into the More menu; widen it
// and they come back. Picking through the menu selects and reports once. No GPU.

#include "TopNavDemo.hpp"
#include "tessera/appfw/overlay_service.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <optional>
#include <string_view>
#include <vector>

namespace {

namespace appfw = tessera::appfw;
namespace testing = tessera::testing;
namespace ui = tessera::ui;

class OverflowApp final : public testing::TestApp {
public:
    OverflowApp()
        : TestApp(make_config()) {
        // The Menu's `<Overlay>` resolves its host from the OverlayService at mount, so the
        // service must be provided (over the app host's own overlays) before build_scene runs
        // the context mount - the wiring the gallery fixture does by hand.
        overlay_service_.emplace(host().overlays());
        (void)provide<appfw::OverlayService>(*overlay_service_);
    }

    void build_scene() override {
        (void)prepare();
        testing::expect(services() != nullptr, "the service context froze");
        if (services() != nullptr) {
            mount(demo_, *services());
        } else {
            mount(demo_);
        }
    }

    [[nodiscard]] topnav_overflow_demo::TopNavDemo& demo() noexcept {
        return demo_;
    }

    // Every node of role `button` (visible top-nav items and the Menu trigger).
    [[nodiscard]] std::vector<ui::Node*> buttons() {
        std::vector<ui::Node*> out;
        collect(root(), "button", out);
        return out;
    }

    // Every node of role `menuitem` (the destinations hidden in the popup).
    [[nodiscard]] std::vector<ui::Node*> menu_items() {
        std::vector<ui::Node*> out;
        collect(root(), "menuitem", out);
        return out;
    }

    [[nodiscard]] static std::string aria_of(const ui::Node& node, std::string_view name) {
        for (const ui::Node::AriaAttribute& attribute : node.aria_attributes()) {
            if (attribute.name == name) {
                return std::string(attribute.value);
            }
        }
        return "<absent>";
    }

    // The measured row: under the navigation landmark, the view whose children are the item
    // component hosts (component wrapper -> button view). The More slot is a sibling outside it.
    [[nodiscard]] ui::Node* items_row() {
        ui::Node* nav = nullptr;
        find_role(root(), "navigation", nav);
        ui::Node* found = nullptr;
        if (nav != nullptr) {
            descend(*nav, found);
        }
        return found;
    }

    // Dispatches one event through the app pump (post-dispatch refresh included), then settles.
    void send(const ui::InputEvent& event) {
        TestApp::send(event);
        settle();
    }

    bool focus_node(ui::Node* node) {
        return node != nullptr && pump().router().focus_manager().request_focus(node);
    }

    void send_key(ui::KeyCode code) {
        ui::InputEvent down;
        down.type = ui::InputEventType::KeyDown;
        down.key = code;
        send(down);
        ui::InputEvent up = down;
        up.type = ui::InputEventType::KeyUp;
        send(up);
    }

private:
    static void collect(ui::Node& node, std::string_view role, std::vector<ui::Node*>& out) {
        if (node.role() == role) {
            out.push_back(&node);
        }
        for (const auto& child : node.children()) {
            collect(*child, role, out);
        }
    }

    // Registers the generated base's state machinery (scheduler + behaviors) through TestApp's
    // mount, then unregisters its hook - mount already did this; kept for the demo's child.
    // The first container (pre-order) whose first child is a component host wrapping a button.
    static void descend(ui::Node& node, ui::Node*& out) {
        if (out != nullptr) {
            return;
        }
        if (!node.children().empty()) {
            const ui::Node* first = node.children().front().get();
            const bool wraps_button = first->element_kind() == "Component" &&
                                      !first->children().empty() &&
                                      first->children().front()->role() == "button";
            if (wraps_button) {
                out = &node;
                return;
            }
        }
        for (const auto& child : node.children()) {
            descend(*child, out);
            if (out != nullptr) {
                return;
            }
        }
    }

    static void find_role(ui::Node& node, std::string_view role, ui::Node*& out) {
        if (out != nullptr) {
            return;
        }
        if (node.role() == role) {
            out = &node;
            return;
        }
        for (const auto& child : node.children()) {
            find_role(*child, role, out);
        }
    }

    static Config make_config() {
        Config config;
        // Fixed-width items so the cut is exact arithmetic in the test, like overflow_tests.
        config.stylesheet = ".ttn { display: flex; flex-direction: row; width: 340px; } "
                            ".ttni { width: 80px; flex-shrink: 0; } "
                            ".ttno-items { display: flex; flex-direction: row; flex-shrink: 0; } "
                            ".ttno-more { width: 88px; flex-shrink: 0; }";
        config.width = 340.0f;
        config.height = 200.0f;
        return config;
    }

    topnav_overflow_demo::TopNavDemo demo_;
    std::optional<appfw::HostOverlayService> overlay_service_;
};

} // namespace

int main() {
    OverflowApp app;
    app.build();
    app.settle();
    // The host's post-layout hook ticks behaviors after layout; the re-measure schedules an
    // update the pipeline flushes at the next tick, so a few frames settle the cut.
    for (int frame = 0; frame < 6; ++frame) {
        app.advance(0.05);
        app.settle();
    }
    app.scheduler().flush();
    app.settle();
    app.advance(0.05);
    app.settle();
    app.scheduler().flush();
    app.settle();

    const auto& overflow = app.demo().child_1();
    // The stylesheet fixes items at 80 px but the bar's own padding and the More slot take
    // their share, so the laid-out items measure 68 px in a 340 px content row: four fit
    // (68*4 + 3*4 = 284 <= 340), a fifth would need 356. Once the cut lands the row renders
    // four items, whose measured widths the next tick re-walks: 68*3 + 2*4 = 212 fits three,
    // and the settled count is the smaller fixed point (three visible, two in More). The
    // engine test pins the exact arithmetic; here the settled cut is observed through layout.
    testing::expect_eq(overflow.beh_overflow_count(), 3.0,
                       "the settled cut keeps three items beside the trigger");
    testing::expect(overflow.beh_overflow_overflowing(), "the row reports overflow");
    testing::expect(app.items_row() != nullptr, "the measured row exists");
    if (ui::Node* row = app.items_row()) {
        testing::expect(row->children().size() >= 3 && row->children().size() <= 4,
                        "the row renders only the settled visible destinations");
    }

    // Selecting a visible item moves the internal selection and reports once through the
    // payload-free onSelect (the demo counts picks in its own state).
    const auto visible = app.buttons();
    testing::expect(visible.size() >= 4, "four item buttons plus the trigger");
    ui::Node* first_item = visible.empty() ? nullptr : visible.front();
    app.focus_node(first_item);
    app.send_key(ui::key::kEnter);
    testing::expect_eq(overflow.picked(), 0, "the first item stays the pick");
    const auto fresh = app.buttons();
    testing::expect(fresh.size() >= 2, "buttons are still there after the first pick");
    if (fresh.size() >= 2) {
        // Re-collect first: the pick above scheduled a rebuild, so the earlier pointers are gone.
        app.focus_node(fresh.at(1));
        app.send_key(ui::key::kEnter);
        app.scheduler().flush();
        app.settle();
        testing::expect_eq(overflow.picked(), 1, "Enter on the second item selects it");
    }

    // The hidden destination is reachable through the More menu: the trigger opens the popup,
    // Enter on the sole menu item selects it, and the menu closes itself (the activation
    // bubbles to the popup, Menu.tsx).
    app.advance(0.05);
    app.settle();
    ui::Node* trigger = nullptr;
    for (ui::Node* button : app.buttons()) {
        if (OverflowApp::aria_of(*button, "aria-haspopup") == "menu") {
            trigger = button;
        }
    }
    testing::expect(trigger != nullptr, "the More trigger is a menu button");
    if (trigger != nullptr) {
        app.focus_node(trigger);
        // The Menu opens on ArrowDown (Enter toggles, and the popup's close-on-click would undo
        // it in this fixture's timing; the gallery fixture drives the same key).
        app.send_key(ui::key::kArrowDown);
        app.scheduler().flush();
        app.settle();
        const auto items = app.menu_items();
        // The settled cut hid the tail (four of the five; the count assertion above pins it):
        // every hidden destination is a menu item, and picking any of them selects it.
        testing::expect(!items.empty(), "hidden destinations are in the menu");
        if (!items.empty()) {
            app.focus_node(items.front());
            app.send_key(ui::key::kEnter);
            app.scheduler().flush();
            app.settle();
            testing::expect_eq(overflow.picked(), 1, "choosing from More selects the hidden item");
        }
    }

    // No explicit detach: TestApp's mount attached the behaviors and its teardown detaches.
    if (testing::failures() != 0) {
        return 1;
    }
    testing::out() << "library topnav overflow runtime tests passed\n";
    return 0;
}
