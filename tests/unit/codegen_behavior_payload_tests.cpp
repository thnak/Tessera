// SPDX-License-Identifier: MIT

// #1178 end to end: the TSX `useHotkeys({ onTrigger: (chord) => ... })` is compiled through the
// real front end into generated C++ (`Chords`), then a chord fired through the router reaches the
// arrow with the behavior's payload: `dispatch_behavior_accelerator` reads the `CallbackPayload`,
// checks its kind and passes the chord to the generated handler, which writes its own state.

#include "Chords.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <optional>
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

bool has_text(const ui::Node& node, std::string_view text) {
    const std::optional<ui::PaintData>& paint = node.paint_data();
    if (paint && paint->text == text) {
        return true;
    }
    for (const auto& child : node.children()) {
        if (has_text(*child, text)) {
            return true;
        }
    }
    return false;
}

ui::InputEvent key_down(ui::KeyCode key, ui::Modifier modifiers) {
    ui::InputEvent event;
    event.type = ui::InputEventType::KeyDown;
    event.key = key;
    event.modifiers = modifiers;
    return event;
}

} // namespace

int main() {
    ui::Node root(1000);
    // The router outlives the component: the component's hotkeys unregister from it when it dies.
    ui::InputRouter router;
    behavior_payload::Chords component;
    component.build(root);
    component.attach_behaviors(router);
    check(has_text(root, "none"), "the label starts at its initial value");

    const ui::InputDispatchResult save =
        router.dispatch(root, key_down('S', ui::Modifier::Control));
    check(component.dispatch_behavior_accelerator(save.accelerator_fired),
          "the fired chord resolves to the arrow");
    component.update();
    check(has_text(root, "ctrl+s"), "the arrow received the chord that fired as its parameter");
    check(has_text(root, "1"), "the arrow ran once");

    const ui::InputDispatchResult escape =
        router.dispatch(root, key_down(ui::key::kEscape, ui::Modifier::None));
    check(component.dispatch_behavior_accelerator(escape.accelerator_fired),
          "a second chord resolves to the same arrow");
    component.update();
    check(has_text(root, "escape"), "the second chord reports its own spelling");
    check(has_text(root, "2"), "the arrow ran twice");

    const ui::InputDispatchResult other = router.dispatch(root, key_down('S', ui::Modifier::Shift));
    check(!component.dispatch_behavior_accelerator(other.accelerator_fired),
          "a binding that did not fire runs nothing");
    check(has_text(root, "escape"), "no handler ran for an unregistered chord");

    // #1188: the second parameter is the chord's KeyEvent record, read through the generated thunk.
    const ui::InputDispatchResult kay = router.dispatch(root, key_down('K', ui::Modifier::Control));
    check(component.dispatch_behavior_accelerator(kay.accelerator_fired),
          "a chord of the record-taking hook resolves to its arrow");
    component.update();
    check(has_text(root, "key-k"), "the arrow read the KeyEvent's key through the payload record");

    if (failures == 0) {
        tessera::testing::out() << "codegen_behavior_payload: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
