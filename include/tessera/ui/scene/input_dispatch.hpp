// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/input.hpp"
#include "tessera/ui/input/key_bindings.hpp"
#include "tessera/ui/scene/click_synthesis.hpp"
#include "tessera/ui/scene/drag_session.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/scene/scroll_physics.hpp"
#include "tessera/ui/scene/scrollbar.hpp"
#include "tessera/ui/scene/static_selection.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>
#include <utility>

namespace tessera::ui {

namespace behavior {
struct Services;
}

// The last primary-pointer sample that can drive hover intent (issue #1890): a mouse or pen
// `PointerMove`/`PointerDown`/`PointerUp` position in scene (window logical px) coordinates,
// stamped with the input event's runtime-clock instant, plus a monotonic sequence number so a
// behavior can tell a new sample from a repeated read of the same one. Touch never updates it (a
// contact has no hover position); window Focus/Blur, a primary cancel and `reset()` invalidate it.
struct PointerSample {
    float x = 0.0f;
    float y = 0.0f;
    double timestamp_s = 0.0;
    std::uint64_t sequence = 0;
    bool valid = false;
};

struct InputDispatchResult {
    bool dispatched = false;
    EventType type = EventType::PointerMove;
    Node* target = nullptr;
    // Stable NodeId of `target` at dispatch time (0 when nothing was dispatched). Additive: the
    // gesture pipeline consumes this so gesture targets are ids, never raw pointers.
    NodeId target_id = 0;
    // True when a handler set `prevent_default` and the dispatcher therefore skipped its default
    // action (currently only Tab focus traversal).
    bool default_prevented = false;
    // True when the default action actually moved focus (Tab/Shift+Tab).
    bool focus_moved = false;
    // BindingId of the accelerator that fired for this key event (0 when none). An accelerator
    // fires only for KeyDown after the focused node's handler and only when the event was not
    // consumed; a fired accelerator suppresses the router's Tab default action.
    BindingId accelerator_fired = kInvalidBindingId;
    // Issue #1327: a context-menu request was dispatched (secondary press, Shift+F10 / Menu key,
    // or a touch long-press translated at the pump) and no handler prevented its default.
    // `context_menu_target` is the node the request was dispatched to, borrowed for the duration
    // of the pump call; the app host shows the default text menu for it.
    bool context_menu_requested = false;
    Node* context_menu_target = nullptr;
    // True when the request came from the keyboard (Shift+F10 / Menu key): the menu anchors at
    // the target's node centre rather than at a pointer position.
    bool context_menu_keyboard = false;
    // The request point in scene (window logical px) coordinates: the press point for a pointer
    // or long-press request, the target node's world-bounds centre for a keyboard one. Valid
    // only when `context_menu_requested`; the app host anchors the default menu here through the
    // overlay point anchor, so it never re-derives a point from the target (which would lose the
    // press position and misplace the menu for a node nested in a scroller or a transform).
    float context_menu_x = 0.0f;
    float context_menu_y = 0.0f;
};

InputDispatchResult dispatch_input(Node& root, const InputEvent& input);

// Routes normalized input to the scene graph and owns the scene's interaction state.
//
// Pointer capture (bounded, allocation-free):
// - Pointers are identified by `InputEvent::pointer_id`. `PointerDown` implicitly captures the hit
//   target for that pointer; `set_pointer_capture`/`release_pointer_capture` expose the same state
//   to custom elements and tests. The map holds at most `kMaxPointerCaptures` pointers; a press
//   past that bound is still dispatched but is not captured.
// - Captures store `{pointer_id, NodeId}` and are resolved under the last dispatched scene root on
//   every use, so a captured subtree removed from (or destroyed with) the scene drops its capture
//   instead of leaving a dangling pointer behind.
// - `PointerMove`/`PointerUp`/`PointerCancel` route to that pointer's capture target, else to the
//   hit target. Releasing one pointer never affects another. `PointerCancel` releases only that
//   pointer; a window `Focus`/`Blur` input event clears every capture.
//
// Hover/active (primary pointer only):
// - The primary pointer is the pointer that went down while no other pointer was captured; it is
//   pointer 0 before the first press. When it goes up or is cancelled, the oldest remaining
//   capture (insertion order) becomes primary, or pointer 0 when none remain. Only the primary
//   pointer drives `Hover`/`Active`.
// - `hovered()` is the deepest hit target of the primary pointer's last `PointerMove` and carries
//   `PseudoState::Hover`. The previous hover target loses the bit on the next move, including a
//   move that hits nothing (pointer left the scene). A hover change also fires the W3C boundary
//   events: `PointerOut` on the old target (bubbling to the common ancestor exclusive),
//   `PointerLeave` per old-chain node below it, then `PointerOver`/`PointerEnter` mirrored for the
//   new chain. `PointerEnter`/`PointerLeave` do not bubble and fire outermost->innermost /
//   innermost->outermost respectively. Touch never fires them.
// - A captured pointer freezes the hover chain for that pointer: its moves still dispatch to the
//   capture target but do not change `hovered()`, the `Hover` bits, or fire boundary events until
//   the capture is released and the pointer moves again.
// - `active()` is the primary pointer's `PointerDown` hit target and carries `PseudoState::Active`
//   until that pointer goes up or is cancelled (or `Focus`/`Blur`/`reset`).
// - A window `Focus`/`Blur` input event drops all captures, the hover chain (firing out/leave), and
//   active: the pointer can no longer be considered over the scene. A primary mouse/pen
//   `PointerCancel` also leaves the hover chain the same way; a touch cancel never owns hover.
//   Scene focus is owned by `FocusManager` and is not changed by those input events.
// - Hover/active targets are also validated by `NodeId` before their bit is cleared, so a removed
//   or destroyed target is never dereferenced. Only the deepest target is hovered; see
//   docs/design/input.md section 7 for the ancestor-chain rule and why it is deferred.
//
// Pointer kinds:
// - `InputEvent::pointer_kind` is forwarded to the scene event. Mouse and pen drive hover (when
//   they are the primary pointer); touch never does, because a contact has no pre-contact hover
//   position. A touch/pen `PointerDown` still becomes `active` and is captured like a mouse
//   press, and touch/pen focus remains pointer modality, so `:focus-visible` stays clear.
// - Capture stays keyed by `pointer_id` only. Ids are document-scoped across kinds: a producer
//   must not reuse an id for two live pointers, and the sampler never coalesces moves of
//   different kinds even if an id is reused.
//
// Focus modality (`:focus-visible`):
// - Pointer-driven focus clears `PseudoState::FocusVisible` on the newly focused node; the
//   Tab/Shift+Tab default action sets it. The `FocusManager` clears the bit on every
//   `request_focus`, so a programmatic request is treated as having no modality; the router calls
//   `FocusManager::set_focus_visible(true)` after a keyboard traversal (also when a Blur handler
//   redirected focus). See docs/design/input.md section 6 for the exact rule.
//
// Keyboard and text:
// - `KeyDown`/`KeyUp` go to the focused node through the normal propagation path; with no focus
//   they are not dispatched. Default actions follow the handlers: the target's own (a text field's
//   editing command), the context-menu chords, Escape (set_escape_default), the click of
//   Enter/Space, accelerators, copy/select-all, Tab, `focusGroup` moves and key scrolling. A
//   KeyDown whose default was prevented also drops the `Text` input it would have produced.
// - Application accelerators (`KeyBindingRegistry`) are evaluated for `KeyDown` after the focused
//   node's handler and only when it did not consume the event (`handled` or `prevent_default`).
//   Chord matching is exact by default (broad/superset and repeat opt-in per binding), and the
//   first matching binding fires. A fired accelerator is reported in
//   `InputDispatchResult::accelerator_fired` and suppresses the Tab focus default action. With no
//   bindings registered key behaviour is unchanged.
// - Single-codepoint `Text` input and the IME composition family (`CompositionStart`/`Update`/
//   `End`, plus multi-codepoint `EditText`) go to the focused node as the matching scene
//   `EventType`, carrying the bounded inline UTF-8 payload and the UTF-16 code-unit selection
//   range. Without focus they are dropped. `prevent_default` is advisory for these events: there
//   is no framework text insertion yet, so it has no default action to suppress.
//
// Click synthesis (issue #6, `ClickSynthesizer` holds the rules): after a primary-pointer
// `PointerUp` the router dispatches `EventType::Click` to the nearest common ancestor of the
// pressed node and the node under the release point, unless the press was cancelled, a touch/pen
// contact left the slop radius, or the release missed the scene. Enter/Space on a focused button
// and `invoke()` (the accessibility Press action) dispatch the same event with another
// `ClickSource`. Click bubbles and, unlike other events, runs generated bindings on every node of
// the bubble path, so `onClick` on a Button fires when its label child is the pressed node.
//
// Static-text selection (issue #1326 slices 2-3b, `StaticSelectionBridge` in
// static_selection.hpp): a primary press on a bridge candidate starts a selection with the click
// streak peeked from the synthesizer, moves while that pointer is held extend it, and the release
// keeps the range - a static selection persists until the next press or until the bridge finds it
// unreadable (the node left the scene, went hidden or unselectable, or its text shrank). The
// router holds only the settled range in plain data; the hit, the controller and the decoration
// publish all live behind the bridge. The copy chord (Ctrl+C, or Cmd+C with no Control held) runs
// only when the key was not consumed by the focused node, no accelerator fired, and the settled
// range is readable - an editable field's own copy therefore always wins, and an empty range
// leaves the chord to the app. The select-all chord (Ctrl+A, or Cmd+A with no Control held) runs
// in the same unconsumed position: a focused editable selects its own content first (its handler
// consumed the key), else the bridge installs the full extent of the anchor's selection scope
// (`user-select: contain`, else the whole window), and installing one reads as consumed for the
// defaults after it. With no bridge installed none of this exists and behaviour is unchanged.
//
// Pseudo-state changes go through `Node::set_pseudo_state`, which marks `Dirty::Style` so
// `:hover`/`:active` rules re-resolve. `hovered()` and `active()` are raw scene pointers: reset or
// destroy the router before destroying a subtree that currently carries one of those states.
class InputRouter {
public:
    // Upper bound on simultaneously captured pointers. Implicit capture on a press beyond the
    // bound is skipped; explicit `set_pointer_capture` reports it in its return value.
    static constexpr std::size_t kMaxPointerCaptures = 8;

    InputDispatchResult dispatch(Node& root, const InputEvent& input);
    // A `FileDrop` event with the files the queue held for it (drag-and-drop-v1.md section 9).
    InputDispatchResult dispatch_file_drop(Node& root, const InputEvent& input, FileList files);
    void reset();

    // Smooths the default action of a notched wheel (docs/specs/interaction-defaults-v1.md section
    // 7.2). Off by default so a dispatcher nobody ticks (a headless script, a unit test) still
    // moves the offset on the event; a window turns it on and ticks `advance_scroll_animations`
    // each frame. App state like the accelerators: it survives `reset()`.
    void set_wheel_smoothing(bool on) {
        wheel_smoothing_ = on;
    }
    [[nodiscard]] bool wheel_smoothing() const {
        return wheel_smoothing_;
    }

    // The fling/overscroll profile the continuous wheel path uses (issue #1861). Off-profile
    // baseline keeps the neutral Default profile, matching `advance_scroll_motion` without one.
    void set_scroll_physics(const ScrollPhysicsProfile& profile) {
        scroll_physics_ = profile;
    }
    [[nodiscard]] const ScrollPhysicsProfile& scroll_physics() const {
        return scroll_physics_;
    }

    // Accessibility Invoke/Press (and any programmatic activation): dispatches a Click with
    // `ClickSource::Accessibility` to `target` under `root`. False when nothing was dispatched.
    bool invoke(Node& root, Node& target);

    // Captures `node` for `pointer_id`, replacing an existing entry. Returns false when `node` is
    // null or when a new entry is needed and the bounded map is full. Explicit capture neither
    // changes the primary pointer nor dispatches anything; the capture ends on that pointer's
    // `PointerUp`/`PointerCancel`, `release_pointer_capture`, or a window `Focus`/`Blur` reset.
    bool set_pointer_capture(Node* node, std::uint32_t pointer_id);
    // Drops the entry for `pointer_id` without touching any other pointer. Does not change the
    // primary pointer; primary hand-off happens only on `PointerUp`/`PointerCancel`.
    void release_pointer_capture(std::uint32_t pointer_id);

    // Capture target for `pointer_id`, resolved under the last dispatched scene root. Null when
    // the pointer is not captured, its entry was released, or the captured node was removed from
    // the scene.
    [[nodiscard]] Node* captured(std::uint32_t pointer_id) const;
    // Single-pointer view used before per-pointer capture: the primary pointer's capture target.
    [[nodiscard]] Node* captured() const {
        return captured(primary_pointer_id_);
    }
    [[nodiscard]] std::uint32_t primary_pointer_id() const {
        return primary_pointer_id_;
    }
    // Both resolve the stored node under the last dispatched root and return null once it has left
    // the scene (a recycled virtual-list row under a wheel scroll, a conditional branch), so a
    // caller walking parents from them never touches a freed node. Cheap while the scene's
    // structure is unchanged: the lookup runs only after an insert or remove.
    [[nodiscard]] Node* hovered() const;
    [[nodiscard]] Node* active() const;
    // The last hover-capable primary pointer sample, or `valid == false` before any and after a
    // blur/reset. Read by `useMenuAim` for its aim triangle and idle clock.
    [[nodiscard]] const PointerSample& pointer_sample() const noexcept {
        return pointer_sample_;
    }
    // The focused node while its activation key (Enter, or Space) is held: the keyboard
    // counterpart of `active()`. Null when no activation key is down or focus moved away.
    [[nodiscard]] Node* key_active() const;

    [[nodiscard]] FocusManager& focus_manager() {
        return focus_manager_;
    }
    [[nodiscard]] const FocusManager& focus_manager() const {
        return focus_manager_;
    }

    // What activating a link does (issue #542). A click that reaches the default phase on a node
    // with role `link` and an `aria-href` (the lowering of `a href`) calls this with the node and
    // its target; the app wires it to `appfw::LinkRouter::open`, which keeps the scene free of the
    // navigation and shell services. A click a handler stopped never reaches it. Like the
    // accelerators, the handler is app state and survives `reset()`.
    using LinkHandler = std::function<void(Node& link, std::string_view href)>;
    void set_link_handler(LinkHandler handler) {
        link_handler_ = std::move(handler);
    }

    // The default action of Escape: the host closes its topmost dismissible overlay (true when one
    // closed). It runs after the key handlers, so `preventDefault` keeps the overlay open, as it
    // does for a browser's dialog. App state like the accelerators: it survives `reset()`.
    using EscapeDefault = bool (*)(void* user);
    void set_escape_default(EscapeDefault action, void* user) {
        escape_default_ = action;
        escape_default_user_ = user;
    }

    // The default action of the back and forward mouse buttons (on release), Alt+Left/Right and
    // the browser keys: the host navigates. It runs after the handlers, so `preventDefault` on the
    // press, the release or the key keeps the page. App state, like the Escape default.
    using HistoryDefault = bool (*)(void* user, bool forward);
    void set_history_default(HistoryDefault action, void* user) {
        history_default_ = action;
        history_default_user_ = user;
    }

    // Application-level keyboard accelerators. The registry is owned by the router and survives
    // `reset()` (bindings are app state, not scene interaction state).
    // The host-owned behavior services (layout read model, window title sink, clipboard) the
    // generated behavior wiring merges into the `Services` it hands each behavior
    // (`behavior::make_services`, ADR-110). The router is the one object every component of a
    // window already shares, so a nested or later-created component sees the same host services
    // without a signature change. Borrowed; the host clears it before the services die. Like the
    // accelerators it is app state and survives `reset()`.
    void set_host_services(const behavior::Services* services) {
        host_services_ = services;
    }
    [[nodiscard]] const behavior::Services* host_services() const {
        return host_services_;
    }

    [[nodiscard]] KeyBindingRegistry& accelerators() {
        return accelerators_;
    }
    [[nodiscard]] const KeyBindingRegistry& accelerators() const {
        return accelerators_;
    }

    // In-app drag and drop (ADR-091, drag-and-drop-v1.md): the session every event passes first.
    // `useDraggable` and `useDropTarget` register with it, and the owner dispatches what it fired.
    [[nodiscard]] DragSession& drag() {
        return drag_;
    }
    [[nodiscard]] const DragSession& drag() const {
        return drag_;
    }

    // Static-text selection (issue #1326 slice 2): the bridge the app host installs so a press
    // over a selectable `Text` node starts a selection. Borrowed by value; the host clears it
    // before the state it points at dies. Like the accelerators it is app state and survives
    // `reset()` (the settled range does not: `reset` revalidates it against the last scene).
    // With no bridge installed (both pointers null) static selection does not exist.
    void set_static_selection_bridge(StaticSelectionBridge bridge) {
        static_selection_bridge_ = bridge;
        static_selection_ = {};
        end_static_selection_gesture();
    }
    [[nodiscard]] const StaticSelectionBridge& static_selection_bridge() const {
        return static_selection_bridge_;
    }
    // The settled static selection as plain data (`node == 0` when none). The range itself is
    // re-read from the live scene before any copy, so a node removed since the release reads as
    // no selection here only after that re-read.
    [[nodiscard]] const StaticSelectionRange& static_selection() const {
        return static_selection_;
    }

private:
    struct CaptureEntry {
        std::uint32_t pointer_id = 0;
        NodeId node_id = 0;
        Node* node = nullptr;
    };

    // Menu bar activation (menubar_activation.cpp): Alt tap, F10 and Escape, run on each key
    // event after the node handlers. Answers whether the key is now taken.
    bool menubar_key(Node& root, const InputEvent& input, bool consumed,
                     InputDispatchResult& result);
    bool take_menubar_key(Node& root, const InputEvent& input, bool consumed);
    bool toggle_menubar(Node& root);
    void leave_menubar(Node& root);

    // Everything a drag session does not take (input_dispatch.cpp).
    InputDispatchResult dispatch_content(Node& root, const InputEvent& input);
    // The drag layer (drag_dispatch.cpp): true when the event belongs to the drag.
    bool drag_take(Node& root, const InputEvent& input, InputDispatchResult& result);
    bool drag_take_lifted(Node& root, const InputEvent& input, InputDispatchResult& result);
    void drag_lift(Node& root);
    // A long press the gesture arena won lifts an armed touch press (the input pump calls it).
    bool drag_long_press(Node& root, std::uint32_t pointer_id);

    void set_hover(Node* target, const InputEvent& input);
    void clear_hover(bool emit_events, const InputEvent& input);
    void set_active(Node* target);
    void clear_active();
    // Records a hover-capable primary pointer sample (issue #1890). Touch samples are ignored.
    void note_pointer_sample(const InputEvent& input);
    // Resolves a stored entry under `root_`; returns null when the node left the scene. Never
    // dereferences `entry.node` unless it is found under the root.
    [[nodiscard]] Node* resolve(const CaptureEntry& entry) const;
    // Resolves (and prunes a stale entry for) one pointer's capture target.
    Node* take_capture_target(std::uint32_t pointer_id);
    void remove_capture(std::uint32_t pointer_id);
    void clear_captures();
    void promote_primary_after(std::uint32_t pointer_id);
    // The overlay scrollbar's pointer half (input_dispatch_scrollbar.cpp): hover shows and pins the
    // thumb, a press on the thumb starts a drag that owns the pointer, a press on the track pages.
    // Returns true when the event was consumed and must not reach the content.
    bool dispatch_scrollbar_pointer(Node& root, const InputEvent& input);
    void release_scrollbar_hover(Node& root);
    // Click synthesis (input_dispatch_click.cpp).
    void synthesize_pointer_click(Node& root, const InputEvent& input);
    void synthesize_key_click(const InputEvent& input, bool consumed);
    // input_dispatch_history.cpp. `history_key` is true when the key navigated.
    [[nodiscard]] static bool is_history_button(PointerButton button) noexcept {
        return button == PointerButton::Back || button == PointerButton::Forward;
    }
    bool history_key(const InputEvent& input);
    void history_button(const InputEvent& input, bool prevented);
    bool dispatch_click(Node& target, ClickSource source, const InputEvent* input);
    bool dispatch_double_click(Node& target, const InputEvent& input);
    // The click's default action (input_dispatch_click.cpp): follow a link, or forward a label's
    // click to its control (`label htmlFor`).
    void run_click_default_action(Node& target);
    // The input pump translates a won long-press into a static-text word selection and uses the
    // handle-drag bit to leave gesture-pan to the handle (issue #1326 tail). Kept private so the
    // public router surface stays the dispatch entry points.
    friend class InputPump;

    // Static-text selection (static_selection_router.cpp): the router's half only - when to ask
    // the bridge, and the settled range it keeps. Every hook is a no-op without a bridge.
    void static_selection_press(Node& root, Node& target, const InputEvent& input, bool primary);
    void static_selection_drag(Node& root, const InputEvent& input);
    void static_selection_release(Node& root, const InputEvent& input);
    // A long-press the gesture arena won (issue #1326 tail): selects the word under the point
    // through the same bridge Press path with a streak of 2, so word boundaries are the
    // double-click ones. Runs whether or not the node has an `onLongPress` handler; a bridge-less
    // router does nothing. The gesture pointer is kept, so a drag after the long press extends
    // the word selection like any other.
    void static_selection_long_press(Node& root, std::uint32_t pointer_id, float x, float y,
                                     PointerKind pointer_kind);
    // True while a touch selection handle drag owns the pointer (issue #1326 tail). The input
    // pump reads it to leave gesture-pan scrolling to the selection: a handle drag claims the
    // pointer before scroll (G-02).
    [[nodiscard]] bool static_selection_handle_drag_active() const;
    // The copy chord's static half (KeyDown 'C' with Control, or Meta without Control): true
    // when a readable range was copied, which also reads as consumed for the checks after it.
    bool static_selection_copy(Node& root, const InputEvent& input);
    // The select-all chord's static half (KeyDown 'A' with Control, or Meta without Control;
    // Alt never counts): true when the bridge installed a readable scope extent, which also
    // reads as consumed for the checks after it. A focused editable's own handler took the
    // chord first (consumed), so this only runs with no editable claim on it.
    bool static_selection_select_all(Node& root, const InputEvent& input);
    // Re-reads the settled range against `root` through the bridge (detached, hidden,
    // unselectable and shrunk ranges drop to none and lose their decoration there).
    void static_selection_revalidate(Node& root);
    // Forgets the gesture in flight (its pointer and any handle claim); the settled range stays.
    void end_static_selection_gesture() noexcept {
        static_selection_pointer_ = 0;
        static_selection_live_ = false;
        handle_drag_pointer_ = 0;
        handle_drag_live_ = false;
    }

    Node* root_ = nullptr;
    Node* hovered_ = nullptr;
    NodeId hovered_id_ = 0;
    PointerSample pointer_sample_{};
    Node* active_ = nullptr;
    NodeId active_id_ = 0;
    // The identity epoch each pointer was last known to be attached at (see hovered()).
    mutable std::uint64_t hovered_epoch_ = 0;
    mutable std::uint64_t active_epoch_ = 0;
    std::uint32_t primary_pointer_id_ = 0;
    std::array<CaptureEntry, kMaxPointerCaptures> captures_{};
    std::size_t capture_count_ = 0;
    FocusManager focus_manager_;
    // Where focus was before Alt or F10 took it to a menu bar, and whether an Alt press is still
    // a lone tap.
    struct MenubarFocus {
        NodeId saved = 0;
        bool active = false;
        bool alt_armed = false;
    };
    MenubarFocus menubar_;
    KeyBindingRegistry accelerators_;
    bool wheel_smoothing_ = false;
    ScrollPhysicsProfile scroll_physics_ = kDefaultScrollPhysics;
    const behavior::Services* host_services_ = nullptr;
    // The thumb drag in flight (one at a time, whichever pointer started it) and the container
    // whose thumb the hovering pointer is holding.
    struct ScrollbarDrag {
        NodeId node_id = 0;
        std::uint32_t pointer_id = 0;
        ScrollbarAxis axis = ScrollbarAxis::Vertical;
        float grab = 0.0f; // pointer distance from the thumb's leading edge
    };
    ScrollbarDrag scrollbar_drag_;
    NodeId scrollbar_hover_id_ = 0;
    bool scrollbar_hover_pinned_ = false;
    ClickSynthesizer clicks_;
    DragSession drag_;
    bool drag_swallow_space_up_ = false;
    LinkHandler link_handler_;
    EscapeDefault escape_default_ = nullptr;
    void* escape_default_user_ = nullptr;
    HistoryDefault history_default_ = nullptr;
    void* history_default_user_ = nullptr;
    bool history_prevented_ = false; // the held history button's press was `preventDefault`ed
    // The last KeyDown was prevented, so the character it would type is dropped (dispatch_text).
    bool text_prevented_ = false;
    // Static-text selection (issue #1326 slice 2): the borrowed bridge (app state, survives
    // `reset()`), the settled range as plain data, and the pointer whose press owns the gesture
    // in flight. The range outlives the gesture; the pointer does not. `static_selection_live_`
    // says whether a gesture is in flight: the pointer id alone cannot, because the platforms
    // deliver the mouse as pointer 0.
    StaticSelectionBridge static_selection_bridge_{};
    StaticSelectionRange static_selection_{};
    std::uint32_t static_selection_pointer_ = 0;
    bool static_selection_live_ = false;
    // The pointer whose press claimed a selection handle (issue #1326 tail), valid while
    // `handle_drag_live_`. Read by the input pump to suppress gesture-pan for the handle drag.
    std::uint32_t handle_drag_pointer_ = 0;
    bool handle_drag_live_ = false;
    // Set while a label's forwarded click runs, so a label that names itself, or a control whose
    // click bubbles to its own label, cannot loop.
    bool in_default_action_ = false;
};

} // namespace tessera::ui
