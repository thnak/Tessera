// SPDX-License-Identifier: MIT

// A behavior callback option end to end (issue #1145): the compiled Saver base registers `ctrl+s`
// through `useHotkeys`, passes the `onTrigger` handler id, and `dispatch_behavior_accelerator`
// maps the router's `accelerator_fired` back to the developer-owned `on_save`.

#include "tessera/testing/err_stream.hpp"
#include "Saver.hpp"
#include "tessera/ui/key_code.hpp"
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

ui::InputEvent key_down(ui::KeyCode key, ui::Modifier modifiers) {
    ui::InputEvent event;
    event.type = ui::InputEventType::KeyDown;
    event.key = key;
    event.modifiers = modifiers;
    return event;
}

void test_chord_runs_the_callback() {
    ui::Node root(1000);
    saver::Saver component;
    component.build(root);
    ui::InputRouter router;
    component.attach_behaviors(router);

    const ui::InputDispatchResult other = router.dispatch(root, key_down('S', ui::Modifier::Shift));
    check(!component.dispatch_behavior_accelerator(other.accelerator_fired),
          "a binding that did not fire runs nothing");
    check(component.saves == 0, "no handler ran for an unregistered chord");

    const ui::InputDispatchResult fired =
        router.dispatch(root, key_down('S', ui::Modifier::Control));
    check(fired.accelerator_fired != ui::kInvalidBindingId, "the chord fires through the router");
    check(component.dispatch_behavior_accelerator(fired.accelerator_fired),
          "the fired binding resolves to the callback");
    check(component.saves == 1, "the developer-owned handler ran once");
    check(component.last_chord == "ctrl+s", "the handler received the chord from the payload");

    component.detach_behaviors();
    const ui::InputDispatchResult gone =
        router.dispatch(root, key_down('S', ui::Modifier::Control));
    check(!component.dispatch_behavior_accelerator(gone.accelerator_fired),
          "a detached behavior runs nothing");
    check(component.saves == 1, "no handler ran after detach");
}

} // namespace

int main() {
    test_chord_runs_the_callback();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
