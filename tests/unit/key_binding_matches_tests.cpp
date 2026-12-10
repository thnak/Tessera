// SPDX-License-Identifier: MIT

// `KeyBindingRegistry::matches` predicts `dispatch` without firing (issue #1200): the web page asks
// it synchronously, from the DOM key handler, to decide whether to cancel the browser default.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input/key_bindings.hpp"

#include <cstdint>

namespace {

using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::KeyBindingRegistry;
using tessera::ui::KeyChord;
using tessera::ui::kInvalidBindingId;
using tessera::ui::Modifier;

int g_failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "key_binding_matches: " << message << "\n";
        ++g_failures;
    }
}

InputEvent key_event(InputEventType type, std::uint32_t key, Modifier modifiers,
                     bool repeat = false) {
    InputEvent event;
    event.type = type;
    event.key = key;
    event.modifiers = modifiers;
    event.repeat = repeat;
    return event;
}

void count(void* user, const InputEvent&) {
    ++*static_cast<int*>(user);
}

} // namespace

int main() {
    KeyBindingRegistry registry;
    int calls = 0;
    registry.add(KeyChord{'S', Modifier::Control}, &count, &calls);
    registry.add(KeyChord{'K', Modifier::Control}, &count, &calls, false, true);

    const InputEvent ctrl_s = key_event(InputEventType::KeyDown, 'S', Modifier::Control);
    expect(registry.matches(ctrl_s), "ctrl+s matches");
    expect(calls == 0, "matches never fires");
    expect(!registry.matches(key_event(InputEventType::KeyDown, 'S', Modifier::None)),
           "a bare s is not the chord");
    expect(!registry.matches(
               key_event(InputEventType::KeyDown, 'S', Modifier::Control | Modifier::Shift)),
           "an exact binding rejects extra modifiers");
    expect(!registry.matches(key_event(InputEventType::KeyUp, 'S', Modifier::Control)),
           "only a key down matches");
    expect(!registry.matches(key_event(InputEventType::KeyDown, 'S', Modifier::Control, true)),
           "a repeat does not match a non-repeat binding");
    expect(registry.matches(
               key_event(InputEventType::KeyDown, 'K', Modifier::Control | Modifier::Shift)),
           "a superset binding matches extra modifiers");
    expect(!registry.matches(key_event(InputEventType::KeyDown, 0, Modifier::Control)),
           "key 0 never matches");
    expect(registry.dispatch(ctrl_s) != kInvalidBindingId && calls == 1,
           "dispatch agrees with matches");

    if (g_failures == 0) {
        tessera::testing::out() << "key_binding_matches: ok\n";
    }
    return g_failures == 0 ? 0 : 1;
}
