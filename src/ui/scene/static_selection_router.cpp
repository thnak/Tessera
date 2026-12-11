// SPDX-License-Identifier: MIT
//
// The router's half of static-text selection (issue #1326 slice 2): decide when to ask the
// bridge, and keep the settled range in plain data. The hit, the controller, the decoration
// publish and the clipboard write all live behind `StaticSelectionBridge`
// (src/ui/scene/static_selection.cpp, in `tessera_app`); this file names no text or hal type, so
// `tessera_scene` keeps its two-library link graph. Every hook is a no-op when no bridge is
// installed, which is what keeps a bridge-less router byte-identical to before.

#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

namespace tessera::ui {
namespace {

bool bridge_ready(const StaticSelectionBridge& bridge) {
    return bridge.candidate != nullptr && bridge.apply != nullptr;
}

bool bridge_live(const StaticSelectionBridge& bridge) {
    return bridge_ready(bridge) && bridge.revalidate != nullptr;
}

// The copy chord, mirroring the editable table's rule where the platform allows it
// (edit_keymap.hpp): Ctrl+C with Alt held belongs to the app, and Meta+C is the macOS copy
// spelling - accepted only while Control is not also held, so Ctrl+Meta+C stays the app's. A
// repeat of the chord copies again, exactly as a focused field's copy repeats.
bool copy_chord(const InputEvent& input) {
    if (input.type != InputEventType::KeyDown || input.key != 'C') {
        return false;
    }
    if (has_modifier(input.modifiers, Modifier::Alt)) {
        return false;
    }
    return has_modifier(input.modifiers, Modifier::Control) ||
           has_modifier(input.modifiers, Modifier::Meta);
}

} // namespace

void InputRouter::static_selection_press(Node& root, Node& target, const InputEvent& input,
                                         bool primary) {
    const StaticSelectionBridge& bridge = static_selection_bridge_;
    if (!primary || !bridge_ready(bridge)) {
        return;
    }
    // The press peeks the streak it would complete; the release-time count in the synthesizer
    // stays authoritative for the click itself. Peeking is what makes a double-click select its
    // word on this PointerDown, before the release.
    const std::uint32_t streak =
        clicks_.streak_at_press(target.id(), input.x, input.y, input.timestamp_s);
    static_selection_ = bridge.apply(bridge.user, root, StaticSelectionAction::Press,
                                     input.pointer_id, input.x, input.y, streak);
    // A press that names no selection (the target is not a candidate, or the hit found no text)
    // still owns the gesture's pointer slot until release, so a later move cannot extend a
    // stale range from an earlier press in another node.
    static_selection_pointer_ = input.pointer_id;
}

void InputRouter::static_selection_drag(Node& root, const InputEvent& input) {
    const StaticSelectionBridge& bridge = static_selection_bridge_;
    if (static_selection_pointer_ == 0 || input.pointer_id != static_selection_pointer_ ||
        !bridge_ready(bridge)) {
        return;
    }
    static_selection_ = bridge.apply(bridge.user, root, StaticSelectionAction::Drag,
                                     input.pointer_id, input.x, input.y, 1);
}

void InputRouter::static_selection_release(Node& root, const InputEvent& input) {
    const StaticSelectionBridge& bridge = static_selection_bridge_;
    if (static_selection_pointer_ == 0 || input.pointer_id != static_selection_pointer_) {
        return;
    }
    static_selection_pointer_ = 0;
    if (bridge_ready(bridge)) {
        // The range stays on the node; only the gesture ends. The bridge publishes nothing here.
        static_selection_ = bridge.apply(bridge.user, root, StaticSelectionAction::Release,
                                         input.pointer_id, input.x, input.y, 1);
    }
}

bool InputRouter::static_selection_copy(Node& root, const InputEvent& input) {
    const StaticSelectionBridge& bridge = static_selection_bridge_;
    if (!bridge_ready(bridge) || !copy_chord(input)) {
        return false;
    }
    // Re-read the settled range against the live scene first: a node removed since the release,
    // or text that shrank under it, must not copy bytes that are no longer there.
    static_selection_revalidate(root);
    if (!static_selection_.readable()) {
        return false;
    }
    static_selection_ = bridge.apply(bridge.user, root, StaticSelectionAction::Copy,
                                     primary_pointer_id_, 0.0f, 0.0f, 1);
    return static_selection_.readable();
}

void InputRouter::static_selection_revalidate(Node& root) {
    const StaticSelectionBridge& bridge = static_selection_bridge_;
    if (!bridge_live(bridge)) {
        return;
    }
    // `root` is the scene of the event being dispatched, so the id lookup resolves against the
    // tree the caller is looking at - never a stored raw pointer.
    static_selection_ = bridge.revalidate(bridge.user, root);
}

} // namespace tessera::ui
