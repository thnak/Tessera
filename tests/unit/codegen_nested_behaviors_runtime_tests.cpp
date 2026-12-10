// SPDX-License-Identifier: MIT

// Issue #1174: a component nested in another keeps its behaviors. The generated `TapHost` calls no
// behavior hook itself, yet its attach/refresh/detach_behaviors forward to the nested `Tap`, whose
// `usePressFeedback` must then react to real pointer input. Before the recursion existed the
// nested behavior stayed detached and its output never left the manifest default.
//
// No GPU: the scene, the router and the behavior are all headless.

#include "tessera/testing/err_stream.hpp"
#include "TapHost.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <string_view>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

// Every container covers the window, so a pointer at (10, 10) hits the press target; the leaf text
// is left empty so the target View, not the label under the pointer, is the hit.
void cover_window(ui::Node& node) {
    if (node.children().empty()) {
        node.set_bounds({0, 0, 0, 0});
    } else {
        node.set_bounds({0, 0, 100, 100});
    }
    for (const auto& child : node.children()) {
        cover_window(*child);
    }
}

ui::InputEvent pointer(ui::InputEventType type) {
    ui::InputEvent event;
    event.type = type;
    event.x = 10;
    event.y = 10;
    event.pointer_id = 1;
    event.pointer_kind = ui::PointerKind::Mouse;
    event.button = ui::PointerButton::Left;
    event.is_primary = true;
    return event;
}

struct Fixture {
    Fixture() {
        host.build(root);
        cover_window(root);
    }

    ui::Node root{1000};
    nested::TapHost host;
    ui::InputRouter router;
};

void test_nested_behavior_attaches() {
    Fixture fixture;
    fixture.host.attach_behaviors(fixture.router);
    check(!fixture.host.tap_pressed(), "a fresh nested behavior reports not pressed");

    fixture.router.dispatch(fixture.root, pointer(ui::InputEventType::PointerDown));
    fixture.host.refresh_behaviors();
    check(fixture.host.tap_pressed(), "pointer down presses the nested component's behavior");

    fixture.router.dispatch(fixture.root, pointer(ui::InputEventType::PointerUp));
    fixture.host.refresh_behaviors();
    check(!fixture.host.tap_pressed(), "pointer up releases it");

    fixture.host.detach_behaviors();
    fixture.router.dispatch(fixture.root, pointer(ui::InputEventType::PointerDown));
    fixture.host.refresh_behaviors();
    check(!fixture.host.tap_pressed(), "a detached nested behavior stays inert");
    fixture.router.dispatch(fixture.root, pointer(ui::InputEventType::PointerUp));
}

void test_unattached_is_inert() {
    Fixture fixture;
    fixture.router.dispatch(fixture.root, pointer(ui::InputEventType::PointerDown));
    fixture.host.refresh_behaviors();
    check(!fixture.host.tap_pressed(), "without attach_behaviors the nested behavior is inert");
}

} // namespace

int main() {
    test_nested_behavior_attaches();
    test_unattached_is_inert();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
