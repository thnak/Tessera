// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/key_code.hpp"
#include "tessera/ui/media/media_event_info.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/gesture_event_payload.hpp"

#include <cstdint>
#include <string_view>
#include <type_traits>

namespace tessera::ui {

// C++ records for the IR/schema event payload records (docs/design/compiler.md section 11 and
// docs/design/scene-graph.md section 6). The schema names (`ClickEvent`, `KeyEvent`, ...) are the
// IR payload names; the mapping table is:
//
//   PointerEvent     -> PointerEventInfo
//   ClickEvent       -> ClickEvent
//   KeyEvent         -> KeyEventInfo
//   FocusEvent       -> FocusEventInfo
//   TextChangeEvent  -> TextChangeEvent   (TextSubmitEvent = TextChangeEvent);
//                       delivered by EventType::TextChange through the typed adapter below
//   TextSelection    -> TextSelection
//   CompositionEvent -> CompositionEvent
//   ScrollEvent      -> ScrollEventInfo
//   WheelEvent       -> WheelEventInfo
//   LongPressEvent   -> LongPressEventInfo
//   GestureEvent     -> GestureEventInfo (Tap/DoubleTap/Drag/Swipe/Pinch/Rotate; issue #1861)
//   ContextMenuEvent -> ContextMenuEventInfo
//   SizeChangeEvent  -> SizeChangeEvent (delivered by layout observation, not an Event)
//   AnimationEvent   -> AnimationEventInfo   (EventType::Animation*, name in Event::text)
//   TransitionEvent  -> TransitionEventInfo  (EventType::Transition*, name in Event::text)
//   ErrorInfo        -> ErrorInfo
//   MediaEvent       -> media::MediaEventInfo (delivered by MediaBinding, not an Event)
//
// Everything here is trivially copyable and allocation-free. String fields are borrowed views into
// the `Event`'s storage (or empty), so a payload is only valid for the duration of the dispatch.
// Fields the scene `Event` does not carry yet are documented as zero/empty: `KeyEventInfo::code`
// is 0, `ErrorInfo` is empty, and `TextChangeEvent::selection_*` come from the scene event's UTF-16
// range.

struct PointerEventInfo {
    float x = 0.0f;
    float y = 0.0f;
    // Border-box extent of the node the handler is written on, in the same logical px as
    // `x`/`y` (issue #1729): the denominator that turns a node-local position into a 0..1
    // fraction synchronously, with no `onSizeChange` state round trip. Zero when the node
    // never had a layout (guard the division with `width > 0 &&`, as the spec example does).
    float width = 0.0f;
    float height = 0.0f;
    std::uint32_t pointer_id = 0;
    PointerKind pointer_kind = PointerKind::Mouse;
    PointerButton button = PointerButton::None;
    float pressure = 0.0f;
    double timestamp_s = 0.0;
    bool is_primary = false;
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
    bool meta = false;
    // The handler node's computed `direction` is `rtl`: a handler that turns `x` or an arrow key
    // into a value mirrors it.
    bool rtl = false;
};

struct ClickEvent {
    float x = 0.0f;
    float y = 0.0f;
    // The bound node's border-box extent, like `PointerEventInfo::width`/`height` (issue
    // #1729): for a keyboard/assistive click `x`/`y` are the node centre, so `x == width / 2`.
    float width = 0.0f;
    float height = 0.0f;
    std::uint32_t pointer_id = 0;
    PointerKind pointer_kind = PointerKind::Mouse;
    PointerButton button = PointerButton::None;
    // Where the activation came from; keyboard and accessibility clicks use the node center.
    ClickSource source = ClickSource::Pointer;
    bool is_primary = false;
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
    bool meta = false;
    bool rtl = false; // like `PointerEventInfo::rtl`
};

struct KeyEventInfo {
    std::uint32_t key = 0;  // Unicode code point of the W3C `key` value in this slice
    std::uint32_t code = 0; // the scene event does not carry a physical code yet
    bool repeat = false;
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
    bool meta = false;
    // The handler's node is the event's target (`e.target === e.currentTarget`); false when the
    // key bubbles from a descendant or is captured on its way to one.
    bool at_target = true;
    bool rtl = false; // like `PointerEventInfo::rtl`
};

struct FocusEventInfo {
    bool operator==(const FocusEventInfo&) const = default;
};

// A committed text-edit payload (docs/specs/text-editing-v1.md section 12). `value` is the new full
// UTF-8 text and is BORROWED: it stays valid only for the duration of the handler call (a generated
// handler that stores it must copy). `selection_start`/`selection_end` are the half-open selection
// as UTF-8 byte offsets (the units `PaintData::TextDecoration` consumes); the schema
// `TextSelection` row still says grapheme offsets and must be aligned in the schema slice.
struct TextChangeEvent {
    std::string_view value;            // borrowed from the edit buffer; valid during dispatch only
    std::string_view target_value;     // the Tessera form: equal to `value`
    std::uint32_t selection_start = 0; // half-open UTF-8 byte offsets
    std::uint32_t selection_end = 0;
};

using TextSubmitEvent = TextChangeEvent;

struct TextSelection {
    std::uint32_t anchor = 0;
    std::uint32_t focus = 0;
};

struct CompositionEvent {
    std::string_view text; // borrowed from Event::text; valid during dispatch only
    std::uint32_t start = 0;
    std::uint32_t end = 0;
};

// Scene scroll payload (EventType::Scroll): `offset_*` are the container's absolute scroll offsets
// after the applied move; the viewport is the scrollport (border box inset by the container's
// `scrollport_insets`) and the content extents come from the node's content size. The applied delta
// itself is `Event::scroll_x`/`scroll_y`, not part of this record (the schema row has offsets
// only).
struct ScrollEventInfo {
    float offset_x = 0.0f;
    float offset_y = 0.0f;
    float viewport_width = 0.0f;
    float viewport_height = 0.0f;
    float content_width = 0.0f;
    float content_height = 0.0f;
};

// Layout-observation payload (docs/design/layout-observation.md section 5.5): border box and
// content box size in logical px. It is delivered by `LayoutObserverSet`, not through an `Event`.
struct SizeChangeEvent {
    float width = 0.0f;
    float height = 0.0f;
    float content_width = 0.0f;
    float content_height = 0.0f;
};

// Image load-outcome payload (#1358, ADR-098): the index of the candidate that loaded, into the
// draw's candidate list (0 for a single-source image). Delivered by the generated component's
// `dispatch_image_loads()`, deferred out of the paint pass; never a scene `Event`.
struct ImageLoadEvent {
    int index = 0;
};

// Wheel payload (EventType::Wheel, jsx-intrinsics-v1 common-and-events.md section 2): the platform
// wheel delta in wheel units with the web sign (positive `delta_y` scrolls content down), and the
// held modifier keys. `prevent_default` is what suppresses the default scroll, so a handler that
// wants to own the gesture cancels it (`e.preventDefault()` is native-only, Q3).
struct WheelEventInfo {
    float delta_x = 0.0f;
    float delta_y = 0.0f;
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
    bool meta = false;
};

// Long-press payload (EventType::LongPress, jsx-intrinsics-v1 common-and-events.md section 2):
// the press position in the bound node's box space, the held duration in seconds when the long
// press fired, and the held modifier keys. There is no phase: the TSX surface fires once.
struct LongPressEventInfo {
    float x = 0.0f;
    float y = 0.0f;
    // The bound node's border-box extent (issue #1729), like `PointerEventInfo::width`.
    float width = 0.0f;
    float height = 0.0f;
    std::uint32_t pointer_id = 0;
    PointerKind pointer_kind = PointerKind::Mouse;
    PointerButton button = PointerButton::None;
    float duration = 0.0f;
    bool is_primary = false;
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
    bool meta = false;
};

// Context-menu payload (EventType::ContextMenu, issue #1327): the request position in node-local
// logical px (the node center for a keyboard request, where there is no pointer) and whether the
// keyboard asked (`keyboard: true` in the TSX record). `scene_x`/`scene_y` are the same point in
// scene (window logical px) coordinates -- the space `<Overlay anchorPoint>` is placed in --
// carried separately because generated bindings only ever see the node-local copy of `x`/`y`.
// `prevent_default` is not part of the record: a generated handler asks for it with
// `e.preventDefault()`, which the adapter reads back onto the scene event exactly like a
// stop-propagation request.
struct ContextMenuEventInfo {
    float x = 0.0f;
    float y = 0.0f;
    // The handler node's border-box extent (issue #1729), like `PointerEventInfo::width`: for a
    // keyboard request `x`/`y` are the node centre, so `x == width / 2`.
    float width = 0.0f;
    float height = 0.0f;
    float scene_x = 0.0f;
    float scene_y = 0.0f;
    bool keyboard = false;
};

// Animation and transition payloads (jsx-intrinsics-v1 common-and-events.md section 5). `name` is
// the `@keyframes` name or the kebab-case property, borrowed from the `Event` (valid during
// dispatch only); `elapsed_time` is in seconds.
struct AnimationEventInfo {
    std::string_view name;
    float elapsed_time = 0.0f;
};

struct TransitionEventInfo {
    std::string_view name;
    float elapsed_time = 0.0f;
};

struct ErrorInfo {
    std::string_view code;
    std::string_view message;
};

constexpr bool modifier_held(Modifier value, Modifier flag) {
    return (static_cast<std::uint8_t>(value) & static_cast<std::uint8_t>(flag)) != 0;
}

inline std::string_view event_text(const Event& event) {
    if (event.text_view != nullptr) {
        return std::string_view(event.text_view, event.text_view_size);
    }
    return event.text_bytes();
}

inline PointerEventInfo pointer_event_info(const Event& event) {
    return PointerEventInfo{event.x,
                            event.y,
                            event.box_width,
                            event.box_height,
                            event.pointer_id,
                            event.pointer_kind,
                            event.button,
                            event.pressure,
                            event.timestamp_s,
                            event.is_primary,
                            modifier_held(event.modifiers, Modifier::Shift),
                            modifier_held(event.modifiers, Modifier::Control),
                            modifier_held(event.modifiers, Modifier::Alt),
                            modifier_held(event.modifiers, Modifier::Meta),
                            event.rtl};
}

inline ClickEvent click_event(const Event& event) {
    return ClickEvent{event.x,
                      event.y,
                      event.box_width,
                      event.box_height,
                      event.pointer_id,
                      event.pointer_kind,
                      event.button,
                      event.click_source,
                      event.is_primary,
                      modifier_held(event.modifiers, Modifier::Shift),
                      modifier_held(event.modifiers, Modifier::Control),
                      modifier_held(event.modifiers, Modifier::Alt),
                      modifier_held(event.modifiers, Modifier::Meta),
                      event.rtl};
}

inline KeyEventInfo key_event_info(const Event& event) {
    return KeyEventInfo{event.key,
                        0,
                        event.repeat,
                        modifier_held(event.modifiers, Modifier::Shift),
                        modifier_held(event.modifiers, Modifier::Control),
                        modifier_held(event.modifiers, Modifier::Alt),
                        modifier_held(event.modifiers, Modifier::Meta),
                        event.phase == EventPhase::Target,
                        event.rtl};
}

// True when `info.key` is the W3C `key` value `name` ("Escape", "ArrowDown", " ", "a"). Generated
// code compares through this because the payload carries the logical key code (key_code.hpp), not
// the string. A single printable letter matches either case; an unknown name matches nothing.
inline bool key_is(const KeyEventInfo& info, std::string_view name) {
    struct Named {
        std::string_view name;
        std::uint32_t code;
    };
    constexpr Named kNamed[] = {
        {"Backspace", key::kBackspace},
        {"Tab", key::kTab},
        {"Enter", key::kEnter},
        {"Escape", key::kEscape},
        {" ", key::kSpace},
        {"Insert", key::kInsert},
        {"Delete", key::kDelete},
        {"Home", key::kHome},
        {"End", key::kEnd},
        {"PageUp", key::kPageUp},
        {"PageDown", key::kPageDown},
        {"ArrowLeft", key::kArrowLeft},
        {"ArrowUp", key::kArrowUp},
        {"ArrowRight", key::kArrowRight},
        {"ArrowDown", key::kArrowDown},
        {"Alt", key::kAlt},
        {"F1", key::kF1},
        {"F2", key::kF1 + 1},
        {"F3", key::kF1 + 2},
        {"F4", key::kF1 + 3},
        {"F5", key::kF1 + 4},
        {"F6", key::kF1 + 5},
        {"F7", key::kF1 + 6},
        {"F8", key::kF1 + 7},
        {"F9", key::kF1 + 8},
        {"F10", key::kF1 + 9},
        {"F11", key::kF1 + 10},
        {"F12", key::kF1 + 11},
    };
    for (const Named& entry : kNamed) {
        if (entry.name == name) {
            return info.key == entry.code;
        }
    }
    if (name.size() == 1) {
        const char c = name[0];
        const std::uint32_t upper = (c >= 'a' && c <= 'z')
                                        ? static_cast<std::uint32_t>(c - 'a' + 'A')
                                        : static_cast<std::uint32_t>(c);
        return info.key == upper;
    }
    return false;
}

inline FocusEventInfo focus_event_info(const Event&) {
    return FocusEventInfo{};
}

inline TextChangeEvent text_change_event(const Event& event) {
    const std::string_view value = event_text(event);
    return TextChangeEvent{value, value, event.selection_start, event.selection_end};
}

inline TextSubmitEvent text_submit_event(const Event& event) {
    return text_change_event(event);
}

// Typed adapter for a generated handler `void on_change(const TextChangeEvent&)`.
//
// The node binding storage is `{function pointer, void* context}` with a generic
// `void(*)(void*, const Event&)` signature, so codegen never has to know about the trampoline: it
// declares one `TextChangeBinding` member per binding and calls `bind_text_change(node, binding)`.
// The binding object must outlive the node (or be unbound before the node is destroyed). The
// trampoline converts the scene `Event` to `TextChangeEvent` and calls the typed handler; the
// payload view is valid only for the duration of that call (see `TextChangeEvent`).
struct TextChangeBinding {
    void (*handler)(void* context, const TextChangeEvent& event) = nullptr;
    void* context = nullptr;

    [[nodiscard]] bool bound() const {
        return handler != nullptr;
    }
};

inline void text_change_trampoline(void* context, const Event& event) {
    auto* binding = static_cast<TextChangeBinding*>(context);
    if (binding == nullptr || binding->handler == nullptr || event.type != EventType::TextChange) {
        return;
    }
    binding->handler(binding->context, text_change_event(event));
}

// Binds a typed change handler on `node`. `NodeT` only needs the scene node's
// `bind_event(EventType, BoundEventHandler, void*)`; keeping this a template lets codegen include
// this header without pulling the node header in here.
template<typename NodeT> bool bind_text_change(NodeT& node, TextChangeBinding& binding) {
    return node.bind_event(EventType::TextChange, &text_change_trampoline, &binding);
}

// Typed adapter for a generated `onSubmit` handler `void onSubmit(const TextSubmitEvent&)`. Same
// shape as `TextChangeBinding`, on the scene's `TextSubmit` type (a text change and a submit carry
// the same value/selection payload).
struct TextSubmitBinding {
    void (*handler)(void* context, const TextSubmitEvent& event) = nullptr;
    void* context = nullptr;

    [[nodiscard]] bool bound() const {
        return handler != nullptr;
    }
};

inline void text_submit_trampoline(void* context, const Event& event) {
    auto* binding = static_cast<TextSubmitBinding*>(context);
    if (binding == nullptr || binding->handler == nullptr || event.type != EventType::TextSubmit) {
        return;
    }
    binding->handler(binding->context, text_submit_event(event));
}

template<typename NodeT> bool bind_text_submit(NodeT& node, TextSubmitBinding& binding) {
    return node.bind_event(EventType::TextSubmit, &text_submit_trampoline, &binding);
}

inline TextSelection text_selection_event(const Event& event) {
    return TextSelection{event.selection_start, event.selection_end};
}

inline CompositionEvent composition_event(const Event& event) {
    return CompositionEvent{event_text(event), 0, 0};
}

inline ScrollEventInfo scroll_event_info(const Event& event) {
    return ScrollEventInfo{event.scroll_offset_x,       event.scroll_offset_y,
                           event.scroll_viewport_width, event.scroll_viewport_height,
                           event.scroll_content_width,  event.scroll_content_height};
}

inline LongPressEventInfo long_press_event_info(const Event& event) {
    return LongPressEventInfo{event.x,
                              event.y,
                              event.box_width,
                              event.box_height,
                              event.pointer_id,
                              event.pointer_kind,
                              event.button,
                              event.hold_duration_s,
                              event.is_primary,
                              modifier_held(event.modifiers, Modifier::Shift),
                              modifier_held(event.modifiers, Modifier::Control),
                              modifier_held(event.modifiers, Modifier::Alt),
                              modifier_held(event.modifiers, Modifier::Meta)};
}

inline ContextMenuEventInfo context_menu_event_info(const Event& event) {
    return ContextMenuEventInfo{
        event.x,       event.y,       event.box_width,         event.box_height,
        event.scene_x, event.scene_y, event.keyboard_triggered};
}

inline WheelEventInfo wheel_event_info(const Event& event) {
    return WheelEventInfo{event.scroll_x,
                          event.scroll_y,
                          modifier_held(event.modifiers, Modifier::Shift),
                          modifier_held(event.modifiers, Modifier::Control),
                          modifier_held(event.modifiers, Modifier::Alt),
                          modifier_held(event.modifiers, Modifier::Meta)};
}

inline AnimationEventInfo animation_event_info(const Event& event) {
    return AnimationEventInfo{event.text_bytes(), static_cast<float>(event.timestamp_s)};
}

inline TransitionEventInfo transition_event_info(const Event& event) {
    return TransitionEventInfo{event.text_bytes(), static_cast<float>(event.timestamp_s)};
}

inline ErrorInfo error_info(const Event&) {
    return ErrorInfo{};
}

static_assert(std::is_trivially_copyable_v<PointerEventInfo>);
static_assert(std::is_trivially_copyable_v<ClickEvent>);
static_assert(std::is_trivially_copyable_v<KeyEventInfo>);
static_assert(std::is_trivially_copyable_v<AnimationEventInfo>);
static_assert(std::is_trivially_copyable_v<TransitionEventInfo>);
static_assert(std::is_trivially_copyable_v<FocusEventInfo>);
static_assert(std::is_trivially_copyable_v<TextChangeEvent>);
static_assert(std::is_trivially_copyable_v<TextSelection>);
static_assert(std::is_trivially_copyable_v<CompositionEvent>);
static_assert(std::is_trivially_copyable_v<ScrollEventInfo>);
static_assert(std::is_trivially_copyable_v<WheelEventInfo>);
static_assert(std::is_trivially_copyable_v<LongPressEventInfo>);
static_assert(std::is_trivially_copyable_v<ContextMenuEventInfo>);
static_assert(std::is_trivially_copyable_v<ErrorInfo>);

} // namespace tessera::ui
