// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/input.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace tessera::ui {

// Tracks the keyboard focus target for a scene tree. Focus changes are dispatched through the
// normal capture/target/bubble path so ancestors can observe them. The manager resolves nodes by
// `NodeId` under the scene root on every operation, so a removed subtree cannot be dereferenced;
// it still stores raw pointers and does not observe destruction, so clear focus before destroying
// a subtree that currently holds it.
//
// `FocusVisible` (the `:focus-visible` heuristic bit) is owned here too: the ring shows for
// keyboard focus only (interaction-defaults-v1 section 8). The manager remembers the modality of
// the last press (`note_input`), and a programmatic move (`request_focus`, `focus_next`, a modal
// restore) keeps it: after a key press the new target shows the ring, after a pointer press or with
// no input yet it does not. Requesting the node that already has focus leaves its ring as it is.
// `set_focus_visible` overrides the answer for the current target. `clear_focus`/`reset` clear both
// `Focus` and `FocusVisible`; moving focus clears both bits on the previous node.
//
// `FocusWithin` (`:focus-within`) is set on the focused node and every ancestor. A focus move
// touches only the nodes whose answer changed (the branch below the common ancestor), so moving
// focus between siblings leaves the shared ancestors' dirty flags alone. `clear_focus` (a window
// Blur, a modal reset) clears the whole chain, and a focused node that left the scene is detected
// by the next focus operation, which clears the chain by id.
//
// Sequential tab order (`focus_next` / `focus_previous`):
//   1. focusable descendants with a positive `tab_index`, ascending; equal values keep depth-first
//      tree order (pre-order);
//   2. focusable descendants with `tab_index == 0`, in depth-first tree order.
// Negative `tab_index` values are skipped by sequential traversal but remain valid targets for
// `request_focus` (programmatic focus). Invisible subtrees are skipped; non-focusable nodes are
// skipped while their children are still visited. Both ends wrap.
class FocusManager {
public:
    // Defines the scene root used to decide whether a node is attached. Requesting focus on the
    // root itself is only accepted after the root is known.
    void set_root(Node& root);

    // Records the modality of a press: a key press makes it keyboard, a pointer press makes it
    // pointer, every other event leaves it. A Control, Alt or Meta chord is an application shortcut
    // and not focus navigation, so it changes nothing (as in Chromium). The router calls this
    // before the event is delivered, so a handler's focus move already sees it.
    void note_input(const InputEvent& input) {
        if (input.type == InputEventType::PointerDown) {
            keyboard_modality_ = false;
        } else if (input.type == InputEventType::KeyDown && input.key != key::kControl &&
                   input.key != key::kAlt && input.key != key::kMeta &&
                   !has_modifier(input.modifiers,
                                 Modifier::Control | Modifier::Alt | Modifier::Meta)) {
            keyboard_modality_ = true;
        }
    }

    // Focuses a visible, attached, focusable node inside the active modal subtree (if any).
    // Invalid requests are rejected without changing the current focus. `Focus` is set on the
    // target, and `FocusVisible` when the last press was a key; it is cleared on the previous one.
    //
    // A successful request also scrolls the node into view: after the Focus event every scrollable
    // ancestor is adjusted (innermost to outermost) so the node's border box is inside that
    // ancestor's scrollport. An already-visible node changes no offset, and programmatic requests
    // scroll exactly like keyboard traversal. A pointer press passes `reveal` false: what was
    // pressed is already where the user is looking, and moving it under the pointer is a jump.
    bool request_focus(Node* node, bool reveal = true);
    void clear_focus();

    // Sets or clears `PseudoState::FocusVisible` on the current focus target (no-op without focus).
    // The input layer uses this to mark keyboard-driven focus; programmatic callers use it to
    // restore the ring explicitly. The change marks `Dirty::Style` through `set_pseudo_state`.
    void set_focus_visible(bool visible);

    [[nodiscard]] Node* focused() const {
        return focused_;
    }

    bool focus_next(Node& root);
    bool focus_previous(Node& root);

    // Honours JSX `autoFocus` (issue #226): focuses the first visible, focusable node under `root`
    // in tree order whose `auto_focus()` is set, unless a node already holds focus. Hosts call it
    // once after the first layout of a tree. Returns true when focus moved.
    bool apply_auto_focus(Node& root);

    // Keeps the modal trap in step with the tree's `focus_trap` nodes (issue #236): the last
    // visible one in tree order becomes the modal root, and when none is left a trap this method
    // set is released, which restores the focus held before it. A trap set through `set_modal_root`
    // is never released here. Hosts call it every frame and the input router before each key event.
    void sync_focus_trap(Node& root);

    // Moves focus among the items of the nearest roving-focus group around the focused node when
    // `key` is an arrow of the group's axis (or Home/End), wrapping at both ends. Returns true
    // when focus moved.
    bool move_in_focus_group(Node& root, KeyCode key);
    // The same with the Ctrl state of the key event, which a `Grid` group reads (Ctrl+Home and
    // Ctrl+End are the first and last cell of the whole grid).
    bool move_in_focus_group(Node& root, KeyCode key, bool ctrl);

    // Typeahead (issue #236): when the focused node sits in a focus group with `typeahead`, the
    // typed character extends a prefix and focus moves to the next item (from the focused one, or
    // after it when the same character repeats) whose `aria-label` starts with it, ignoring ASCII
    // case. The prefix resets after one second without typing (`time_s` is the input timestamp).
    // Returns true when focus moved.
    bool typeahead(Node& root, std::uint32_t codepoint, double time_s);

    // Restricts focus to `node` and its descendants. Setting a trap saves the current focus when
    // it is outside the new subtree and moves focus to the first sequential candidate inside it
    // (or clears focus when the subtree has no candidates). `nullptr` is equivalent to
    // `clear_modal_root`.
    //
    // `clear_modal_root` releases the trap and restores the saved focus when that node is still
    // attached, visible, focusable, and allowed by the current trap state; otherwise the current
    // focus stays where it is.
    //
    // A modal root that is removed or destroyed without an explicit clear is detected by the next
    // focus operation through the id lookup: the trap is released and the saved focus restored.
    // Returns false (leaving state unchanged) when `node` is not attached, visible, or has an
    // invisible ancestor.
    bool set_modal_root(Node* node);
    void clear_modal_root();

    // Drops focus and any modal trap without restoring the saved focus. Dispatches `Blur` for the
    // current target when it is still reachable, and emits no `Focus`.
    void reset();

    // Resolves the active modal root, or nullptr when no trap is active (or the saved root is no
    // longer part of the scene root).
    [[nodiscard]] Node* modal_root() const;

    // True when `node` may receive focus under the active trap (always true without a trap).
    [[nodiscard]] bool allows_focus(const Node& node) const;

private:
    [[nodiscard]] bool is_attached(const Node& node) const;
    [[nodiscard]] bool is_valid(const Node& node) const;
    [[nodiscard]] bool is_within_modal(const Node& node) const;
    [[nodiscard]] Node* find_node(NodeId id) const;
    void refresh_state();
    // Moves `FocusWithin` from the chain of `previous` to the chain of `current` (either may be
    // null), skipping the ancestors both share.
    void move_focus_within(Node* previous, Node* current);
    static void show_ring(Node& node, bool visible);
    void release_modal_trap();
    bool focus_first_in_modal();
    bool move_focus(Node& root, bool forward);

    bool trap_owned_ = false;
    bool keyboard_modality_ = false; // the last press was a key (`note_input`)
    std::string typeahead_prefix_;
    double typeahead_time_s_ = 0.0;
    // Roving-focus group id -> the item that holds its Tab stop (issue #236).
    std::unordered_map<NodeId, NodeId> roving_active_;
    Node* focused_ = nullptr;
    NodeId focused_id_ = 0;
    // Ids of the nodes carrying `FocusWithin`, so a removed focus target can still be unwound.
    std::vector<NodeId> within_ids_;
    Node* root_ = nullptr;
    Node* modal_root_ = nullptr;
    NodeId modal_root_id_ = 0;
    Node* saved_focus_ = nullptr;
    NodeId saved_focus_id_ = 0;
};

} // namespace tessera::ui
