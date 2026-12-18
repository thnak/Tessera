// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

// The event vocabulary of the scene graph, split out of `event.hpp` so a header that only needs to
// name an event kind (a binding table, a dispatch signature) does not pull in `input.hpp` and the
// whole `Event` payload. `event.hpp` includes this and adds the payload; nothing here depends on
// it, so the two can be included in either order.
//
// Why it matters: `node_metadata.hpp` stores `EventType` in its binding table and `node.hpp` is
// included by 80 translation units. Before this split, naming an event kind cost every one of them
// the ~41k preprocessed lines of `event.hpp` (measured: 0.33 s per TU).
namespace tessera::ui {

enum class EventType : std::uint8_t {
    PointerDown,
    PointerUp,
    PointerMove,
    Wheel,
    Text,
    KeyDown,
    KeyUp,
    // Dispatched by `FocusManager` to the (previous) focused node through the normal capture ->
    // target -> bubble path; generated bindings run on every bubble-path node like `Click`, so a
    // wrapper's `onFocus`/`onBlur` sees a descendant's focus (the Tooltip trigger). Focus does not
    // bubble like the web's `focus`/`blur` non-bubbling pair: Tessera has one pair, and `focusin`/
    // `focusout` have no separate spelling.
    Focus,
    Blur,
    // Boundary events fired when the hover target changes. `PointerOver`/`PointerOut` bubble from
    // their target down to (excluding) the deepest common ancestor of the old/new chains;
    // `PointerEnter`/`PointerLeave` do not bubble and fire once per node strictly below that
    // ancestor. Touch never produces them and pointer capture suppresses them (see input.md Â§7).
    PointerOver,
    PointerOut,
    PointerEnter,
    PointerLeave,
    // IME/text events, delivered to the focused node only. `EditText` carries committed
    // multi-codepoint text; the composition events carry the in-progress composition string.
    // `prevent_default` is advisory for these: there is no framework text insertion yet, so it is
    // a documented no-op until the text editor consumes it.
    CompositionStart,
    CompositionUpdate,
    CompositionEnd,
    EditText,
    // A committed text edit from an attached edit controller (docs/specs/text-editing-v1.md
    // section 12). One event per committed mutation (insert/replace/delete/backspace/delete or an
    // IME commit), never for preedit updates. `text_view`/`selection_*` below carry the payload;
    // generated `onChange` handlers bind through the typed adapter in event_payloads.hpp.
    TextChange,
    // A submitted single-line field (issue #1246): Enter in a focused `TextInput` whose text has
    // not cancelled the default. Dispatched to the field and then bubbles, in the normal capture ->
    // target -> bubble order, so an enclosing form or a sibling listener sees it. Carries the same
    // value/selection payload as `TextChange`; the generated `onSubmit` binds the typed adapter in
    // `event_payloads.hpp`. Produced by the edit controller, never by a platform.
    TextSubmit,
    // Synthesized activation (issue #6): same-target pointer press and release, Enter/Space on a
    // focused button, or an accessibility invoke. Produced by the InputRouter, never by a
    // platform; `Event::click_source` records which path fired it. Bubbles like a pointer event.
    Click,
    // Emitted by the scene to a scroll container whose offset actually changed (wheel scrolling,
    // `scroll_to`/`scroll_by`, `scroll_into_view`) and dispatched in the normal
    // capture -> target -> bubble order. It is a scene event, not an OS event: the platform never
    // produces it, and a wheel event still precedes it (see wheel_dispatch.cpp). `scroll_x`/
    // `scroll_y` carry the delta the container applied with the web sign (positive `scroll_y`
    // scrolls content down), while `ScrollEventInfo` carries the resulting offsets and the
    // container's viewport/content metrics. `handled` is recorded normally; `prevent_default` is
    // advisory and cannot retroactively undo an applied scroll in V1 (pre-checking/clamping before
    // the move is a later slice). A handler that scrolls the same container again applies that move
    // and does not re-emit (bounded re-entrancy guard in scroll.cpp).
    Scroll,
    // A hardware volume key (docs/specs/studio-device-profiles-v1.md section 4), delivered to the
    // focused node in the normal capture -> target -> bubble order. The framework has no default
    // action for it: `volume_direction` carries which key, and an unhandled event is simply
    // dropped. BackRequested is not a scene event: the host resolves it against overlays and
    // navigation before the scene sees input.
    VolumeKey,
    // Life-cycle events of a stylesheet animation or transition (docs/specs/jsx-intrinsics-v1/
    // common-and-events.md section 5). Produced by the frame pipeline from the animation runtime's
    // queue at the tick boundary, never by a platform. They bubble (the target's bindings, then
    // each ancestor's), are not cancelable and have no capture-phase handlers. The animation or
    // property name is the borrowed `Event::text`, the elapsed time in seconds is
    // `Event::timestamp_s`; `animation_event_info`/`transition_event_info` map them to the
    // generated records.
    AnimationStart,
    AnimationIteration,
    AnimationEnd,
    AnimationCancel,
    TransitionRun,
    TransitionStart,
    TransitionEnd,
    TransitionCancel,
    // Synthesized by the InputRouter (issue #1328): the second pointer click on the same target
    // within `ClickSynthesizer::kDoubleClickSeconds` and `kDoubleClickSlop`, dispatched right after
    // that click's own `Click`. Appended after the animation events so `is_animation_event` keeps
    // its range. Carries the pointer fields of the click; bubbles through bindings like `Click`.
    DoubleClick,
    // A context-menu request (issue #1327, interaction-defaults-v1 section 5): a secondary-button
    // press, Shift+F10 or the Menu key on the focused node, or a touch long-press the gesture arena
    // claimed. Synthesized by the InputRouter (pointer and keyboard) or the app host (long-press),
    // never by a platform: the platform only delivers the secondary press and the keys. Bubbles
    // through bindings like `Click`; `Event::keyboard_triggered` records the keyboard path and
    // `prevent_default` suppresses the default text menu. Appended after `DoubleClick` so
    // `is_animation_event` keeps its range and no enumerator value changes.
    ContextMenu,
    // Synthesized by the gesture arena's long-press recognizer through the InputPump (issue
    // #1328): dispatched once, when the press has been held for the recognizer's threshold within
    // its slop, to the node hit at PointerDown. The recognizer's Ended/Canceled phases are not
    // scene events. Appended after `DoubleClick` so `is_animation_event` keeps its range. Carries
    // the pointer fields of the press and the held duration (`Event::hold_duration_s`); bubbles
    // through bindings like `Click`.
    // (Issue #1328.)
    LongPress,
    // A pointer sequence cancelled by the platform (the OS reclaimed the contact, gesture
    // arbitration lost it, the device was removed): the InputRouter dispatches it to the
    // pointer's capture target - the node its PointerDown hit - BEFORE releasing capture,
    // click tracking and hover/active, so the handler learns the stroke ended abnormally and can
    // discard it, exactly like the web's `pointercancel` (issue #1704). Carries the pointer
    // fields and node-space position like every other pointer event. Appended last so no
    // enumerator value changes and `is_animation_event` keeps its range. A window Focus/Blur
    // input never synthesizes it per pointer (the clear-all reset is unchanged).
    PointerCancel,
    // Gesture props (issue #1861, scroll-and-gestures-v1 section 5.3): the gesture arena's
    // Tap/DoubleTap/Drag/Swipe/Pinch/Rotate events routed to the scene graph. Each carries a
    // borrowed `Event::gesture` payload (`gesture_event_info`) and bubbles through generated
    // bindings; the capture forms run in the Capture phase. Appended after PointerCancel so no
    // enumerator value changes.
    Tap,
    DoubleTap,
    Drag,
    Swipe,
    Pinch,
    Rotate
};

// True for the eight animation and transition events, which bubble through generated bindings.
constexpr bool is_animation_event(EventType type) {
    return type >= EventType::AnimationStart && type <= EventType::TransitionCancel;
}

enum class ClickSource : std::uint8_t { Pointer, Keyboard, Accessibility };

enum class EventPhase : std::uint8_t { Capture, Target, Bubble };

} // namespace tessera::ui
