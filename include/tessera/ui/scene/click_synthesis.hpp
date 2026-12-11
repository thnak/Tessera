// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/input.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace tessera::ui {

// Decides when a press/release pair, a key, or an invoke becomes a `Click` (issue #6). The
// InputRouter owns one and does the dispatching; this class holds only the bounded press state and
// the pure rules, so the rules are unit-testable without a scene.
//
// Clicks on one node form a *streak* (issue #1326): consecutive clicks within
// `kDoubleClickSeconds` and `kDoubleClickSlop` of the previous one count 1, 2, 3, ... A timeout,
// a slop break, or a different node restarts the count at 1. The `DoubleClick` event still fires
// exactly when the streak reaches 2; a third click continues the streak without re-firing it, so
// triple-click owners (word/paragraph selection, issue #1326) read the count from `register_click`.
//
// Pointer rule (DOM-like): a click needs a press and a release of the same primary pointer, the
// left button (or a touch/pen contact), no slop excursion, and a release that hits inside the
// scene. It fires on the nearest common ancestor of the pressed node and the node under the release
// point, so press-A-release-B never clicks A (it bubbles from their shared parent, where only a
// container handler hears it), while press-on-label-release-on-button clicks the button. A cancel,
// a window focus change or a lost press never clicks.
//
// Slop: touch and pen contacts that travel more than the slop radius from the press point are
// pans, not clicks. A mouse has no slop (release on the same element still clicks after a drag),
// matching the DOM.
//
// Keyboard rule: Enter on key-down (not auto-repeat) and Space on key-up after its own key-down
// activate the focused button (element kind `Button` or role `button`) unless the key event was
// consumed or Control/Alt/Meta is held.
class ClickSynthesizer {
public:
    // Bounded like the router's capture map: a press past the bound is dispatched normally but can
    // never become a click.
    static constexpr std::size_t kMaxPresses = 8;
    static constexpr float kTouchSlop = 10.0f;
    static constexpr float kPenSlop = 6.0f;
    // Two pointer clicks on one node, at most this far apart in time and space, make a double
    // click.
    static constexpr double kDoubleClickSeconds = 0.5;
    static constexpr float kDoubleClickSlop = 8.0f;

    struct Press {
        std::uint32_t pointer_id = 0;
        NodeId node_id = 0;
        Node* node = nullptr;
        float x = 0.0f;
        float y = 0.0f;
        PointerKind kind = PointerKind::Mouse;
        bool exceeded_slop = false;
    };

    // Records a primary-pointer press on `target`. Non-primary pointers and non-left mouse buttons
    // are ignored and can never click.
    void press(Node& target, const InputEvent& input, bool primary);
    // Marks the press as a pan once a touch/pen contact leaves the slop radius.
    void move(const InputEvent& input);
    // Removes and returns the press for `input.pointer_id`; false when none is recorded.
    bool take(std::uint32_t pointer_id, Press& out);
    void cancel(std::uint32_t pointer_id);
    // Records a completed pointer click on `target` at (x, y) and time `t` (seconds) and returns
    // its streak: 1 for a fresh click, 2 for a second click within the double-click window
    // (`kDoubleClickSeconds`/`kDoubleClickSlop`, same node), 3 for a third in a row, and so on.
    // A timeout, a slop break, or a different node restarts the streak at 1. The `DoubleClick`
    // event is still exactly the streak-2 case (see `synthesize_pointer_click`).
    [[nodiscard]] std::uint32_t register_click(NodeId target, float x, float y, double t);
    // The streak a press at (x, y) on `target` at time `t` WOULD complete if released as a click
    // there: the previous streak plus one when that click is still within the double-click window
    // of it, else 1. This is a peek: it consumes and resets nothing, so calling it at `PointerDown`
    // (word selection must start on the second press, before the release) leaves `register_click`
    // the authority on the count the release actually completes.
    [[nodiscard]] std::uint32_t streak_at_press(NodeId target, float x, float y, double t) const;
    void clear();

    [[nodiscard]] static bool button_can_click(PointerButton button) {
        return button == PointerButton::Left || button == PointerButton::None;
    }
    // The deepest node that is `a` or an ancestor of both; null when either is null or the nodes
    // live in different trees.
    [[nodiscard]] static Node* common_ancestor(Node* a, Node* b);
    // True for nodes the keyboard activates: element kind `Button` or role `button`, `switch`,
    // `checkbox`, `radio` (issue #1035) or `link` (Enter only).
    [[nodiscard]] static bool keyboard_activatable(const Node& node);
    // True when Enter (not only Space) activates the node: a button, a switch or a link.
    [[nodiscard]] static bool enter_activates(const Node& node);

    // Feeds one key event for the focused node. Returns true when it completes an activation:
    // Enter key-down, or Space key-up following Space key-down on the same node.
    bool key(InputEventType type, KeyCode key, bool repeat, Modifier modifiers, const Node* focused,
             bool consumed);

    // The node whose activation key (Enter, or Space where it activates) is down right now, 0 when
    // none: set by an eligible key-down, cleared by the key-up. It is what a press-feedback
    // behavior reads to report a keyboard press (issue #1183).
    [[nodiscard]] NodeId key_held_id() const {
        return key_held_id_;
    }

private:
    std::array<Press, kMaxPresses> presses_{};
    std::size_t press_count_ = 0;
    NodeId space_armed_id_ = 0;
    NodeId key_held_id_ = 0;
    NodeId last_click_id_ = 0;
    float last_click_x_ = 0.0f;
    float last_click_y_ = 0.0f;
    double last_click_t_ = 0.0;
    // Streak of the last recorded click (issue #1326): how many consecutive in-window clicks on
    // `last_click_id_` led to it, so the next one registers as one more. 0 when no click is
    // recorded (`last_click_id_ == 0`).
    std::uint32_t last_click_streak_ = 0;
};

} // namespace tessera::ui
