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

// The select-all chord (issue #1326 slice 3b): the copy chord's shape with 'A'. Ctrl+A, and
// Meta+A with no Control held (the macOS spelling), Alt never counts, Ctrl+Meta does not. The
// editable table's own Ctrl+A (edit_keymap.hpp) is narrower - mid-table it requires Control and
// forbids nothing - but a focused field consumes that chord before this router default ever
// runs, so the two never compete; mirroring copy's shape here keeps the static chords symmetric.
bool select_all_chord(const InputEvent& input) {
    if (input.type != InputEventType::KeyDown || input.key != 'A') {
        return false;
    }
    if (has_modifier(input.modifiers, Modifier::Alt)) {
        return false;
    }
    if (has_modifier(input.modifiers, Modifier::Meta)) {
        return !has_modifier(input.modifiers, Modifier::Control);
    }
    return has_modifier(input.modifiers, Modifier::Control);
}

} // namespace

const Node* selection_scope_root(const Node& node) noexcept {
    // The run-top rule (issue #1326 slice 3b): `user-select` is inherited, so a contain element's
    // descendants store Contain too, and there is no side bit to say which ancestor specified it.
    // The scope root is therefore the top of the contiguous Contain run: walk up while the stored
    // value is Contain and take the highest such node - the element whose specified value is
    // contain, since its parent is not Contain. A non-Contain ancestor ends the run, so a contain
    // element under an `auto` parent scopes to itself, and nested contain resolves to the
    // outermost of the run. Self counts (a text node carrying contain scopes to itself).
    const Node* top = nullptr;
    for (const Node* current = &node;
         current != nullptr && current->user_select() == UserSelect::Contain;
         current = current->parent()) {
        top = current;
    }
    return top;
}

void InputRouter::static_selection_press(Node& root, Node& target, const InputEvent& input,
                                         bool primary) {
    const StaticSelectionBridge& bridge = static_selection_bridge_;
    if (!primary || !bridge_ready(bridge) || drag_.phase() != DragSession::Phase::Idle) {
        return; // a press on a drag source drags; it does not select
    }
    // The press peeks the streak it would complete; the release-time count in the synthesizer
    // stays authoritative for the click itself. Peeking is what makes a double-click select its
    // word on this PointerDown, before the release.
    const std::uint32_t streak =
        clicks_.streak_at_press(target.id(), input.x, input.y, input.timestamp_s);
    // A touch press on a handle claims the pointer for an endpoint drag before anything else (the
    // bridge re-checks the hit, so a stale comment here cannot start one); see G-02.
    handle_drag_live_ = input.pointer_kind == PointerKind::Touch && primary &&
                        bridge.handle_hit != nullptr &&
                        bridge.handle_hit(bridge.user, root, input.x, input.y);
    handle_drag_pointer_ = handle_drag_live_ ? input.pointer_id : 0;
    static_selection_ =
        bridge.apply(bridge.user, root, StaticSelectionAction::Press, input.pointer_id, input.x,
                     input.y, streak, input.pointer_kind);
    // A press that names no selection (the target is not a candidate, or the hit found no text)
    // still owns the gesture's pointer slot until release, so a later move cannot extend a
    // stale range from an earlier press in another node.
    static_selection_pointer_ = input.pointer_id;
    static_selection_live_ = true;
}

void InputRouter::static_selection_drag(Node& root, const InputEvent& input) {
    const StaticSelectionBridge& bridge = static_selection_bridge_;
    if (!static_selection_live_ || input.pointer_id != static_selection_pointer_ ||
        !bridge_ready(bridge)) {
        return;
    }
    static_selection_ = bridge.apply(bridge.user, root, StaticSelectionAction::Drag,
                                     input.pointer_id, input.x, input.y, 1, input.pointer_kind);
}

void InputRouter::static_selection_release(Node& root, const InputEvent& input) {
    const StaticSelectionBridge& bridge = static_selection_bridge_;
    if (!static_selection_live_ || input.pointer_id != static_selection_pointer_) {
        return;
    }
    end_static_selection_gesture();
    if (bridge_ready(bridge)) {
        // The range stays on the node; only the gesture ends. The bridge publishes nothing here.
        static_selection_ = bridge.apply(bridge.user, root, StaticSelectionAction::Release,
                                         input.pointer_id, input.x, input.y, 1, input.pointer_kind);
    }
}

bool InputRouter::static_selection_select_all(Node& root, const InputEvent& input) {
    const StaticSelectionBridge& bridge = static_selection_bridge_;
    if (!bridge_ready(bridge) || !select_all_chord(input)) {
        return false;
    }
    if (bridge.select_all == nullptr) {
        return false;
    }
    // The anchor, by id only: the focused node when there is one (a focused editable already
    // consumed the chord above, so focus here is a non-editable anchor), else the hovered node,
    // else 0 for the scene root (the whole-window scope). The bridge re-resolves the id under
    // `root` on every chord, so a node removed since focus/hover was set fails soft instead of
    // anchoring on a stranger. A scope with no candidate text installs nothing and the chord
    // stays the app's.
    NodeId anchor_id = 0;
    if (Node* focused = focus_manager_.focused()) {
        anchor_id = focused->id();
    } else if (Node* hovered_node = hovered()) {
        anchor_id = hovered_node->id();
    }
    static_selection_ = bridge.select_all(bridge.user, root, anchor_id);
    return static_selection_.readable();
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
                                     primary_pointer_id_, 0.0f, 0.0f, 1, input.pointer_kind);
    return static_selection_.readable();
}

void InputRouter::static_selection_long_press(Node& root, std::uint32_t pointer_id, float x,
                                              float y, PointerKind pointer_kind) {
    const StaticSelectionBridge& bridge = static_selection_bridge_;
    if (!bridge_ready(bridge)) {
        return;
    }
    // The press that started the contact owns its pointer slot; a stale long-press from another
    // pointer must not replace the selection of the one in flight.
    if (static_selection_live_ && static_selection_pointer_ != pointer_id) {
        return;
    }
    // The word expansion is the double-click streak, so a press with clicks == 2 selects exactly
    // the segment a double-click would (the controller reads `word_set`, never a second rule).
    static_selection_ = bridge.apply(bridge.user, root, StaticSelectionAction::Press, pointer_id, x,
                                     y, 2, pointer_kind);
    static_selection_pointer_ = pointer_id;
    static_selection_live_ = true;
}

bool InputRouter::static_selection_handle_drag_active() const {
    // The bridge does not expose the handle bit through the plain-data seam: the router records
    // it from the press it routed. `handle_drag_pointer_` is that record, and release clears it.
    return handle_drag_live_;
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
