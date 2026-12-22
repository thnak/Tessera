// SPDX-License-Identifier: MIT
//
// Focus/Blur generated bindings bubble like Click: a wrapper's `onFocus` must see a descendant's
// focus (the Tooltip trigger, whose wrapper is not itself focusable). Key bindings do
// too (key_propagation_tests.cpp has the rest of the key model). Driven through the FocusManager,
// exactly as the generated handlers receive them.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <memory>

namespace {

using tessera::ui::Event;
using tessera::ui::EventType;
using tessera::ui::FocusManager;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::Node;

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "event_focus_bubble: " << message << "\n";
        ++failures;
    }
}

struct WrapperLog {
    int focuses = 0;
    int blurs = 0;
    int keys = 0;
};

void count_focus(void* context, const Event&) {
    ++static_cast<WrapperLog*>(context)->focuses;
}
void count_blur(void* context, const Event&) {
    ++static_cast<WrapperLog*>(context)->blurs;
}
void count_key(void* context, const Event&) {
    ++static_cast<WrapperLog*>(context)->keys;
}

// root(1) -> wrapper(2) -> first(3), second(4); root -> outside(5).
struct Scene {
    Node root{1};
    Node* wrapper = nullptr;
    Node* first = nullptr;
    Node* second = nullptr;
    Node* outside = nullptr;
    WrapperLog log;
    FocusManager manager;
    InputRouter router;

    Scene() {
        root.set_bounds({0, 0, 500, 500});
        auto wrapper_node = std::make_unique<Node>(2);
        wrapper_node->set_bounds({0, 0, 200, 200});
        wrapper = &root.add_child(std::move(wrapper_node));
        first = focusable_child(*wrapper, 3, {10, 10, 50, 50});
        second = focusable_child(*wrapper, 4, {100, 10, 50, 50});
        outside = focusable_child(root, 5, {300, 10, 50, 50});
        expect(wrapper->bind_event(EventType::Focus, &count_focus, &log), "focus binding installs");
        expect(wrapper->bind_event(EventType::Blur, &count_blur, &log), "blur binding installs");
        expect(wrapper->bind_event(EventType::KeyDown, &count_key, &log), "key binding installs");
        manager.set_root(root);
        router.focus_manager().set_root(root);
    }

    Node* focusable_child(Node& parent, tessera::ui::NodeId id,
                          const tessera::rendering::rhi::Rect& bounds) {
        auto node = std::make_unique<Node>(id);
        node->set_bounds(bounds);
        node->set_focusable(true);
        return &parent.add_child(std::move(node));
    }
};

void test_wrapper_sees_descendant_focus_and_blur() {
    Scene scene;
    expect(scene.manager.request_focus(scene.first), "focus inside the wrapper");
    expect(scene.log.focuses == 1, "the wrapper's onFocus sees a descendant's focus");
    expect(scene.log.blurs == 0, "no blur yet");
    expect(scene.manager.request_focus(scene.outside), "focus leaves the wrapper");
    expect(scene.log.blurs == 1, "the wrapper's onBlur sees focus leaving");
}

void test_focus_between_descendants_bubbles_both_ways() {
    Scene scene;
    expect(scene.manager.request_focus(scene.first), "focus the first descendant");
    expect(scene.log.focuses == 1, "the wrapper sees the first focus");
    expect(scene.manager.request_focus(scene.second), "focus the sibling descendant");
    expect(scene.log.blurs == 1 && scene.log.focuses == 2,
           "moving between descendants blurs then focuses through the wrapper");
}

void test_key_binding_bubbles() {
    Scene scene;
    expect(scene.router.focus_manager().request_focus(scene.first), "focus inside the wrapper");
    expect(scene.log.focuses == 1, "the wrapper's onFocus ran");
    InputEvent key;
    key.type = InputEventType::KeyDown;
    key.key = 0x41;
    const auto result = scene.router.dispatch(scene.root, key);
    expect(result.dispatched, "the key dispatches to the focused node");
    expect(scene.log.keys == 1, "a KeyDown binding runs for a key pressed on a descendant");
}

} // namespace

int main() {
    test_wrapper_sees_descendant_focus_and_blur();
    test_focus_between_descendants_bubbles_both_ways();
    test_key_binding_bubbles();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "event focus bubble tests passed\n";
    return 0;
}
