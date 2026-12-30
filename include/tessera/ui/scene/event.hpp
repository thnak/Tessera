// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/input.hpp"
#include "tessera/ui/scene/event_type.hpp"

#include <cstdint>
#include <string_view>

namespace tessera::ui {

struct GestureEvent; // the borrowed payload of the gesture EventTypes (gesture.hpp)

// A scene-level event. `handled` and `prevent_default` are advisory flags: `handled` records that
// a handler consumed the event, `prevent_default` asks the dispatcher to skip its default action
// (V1: Tab focus traversal, the wheel scroll). Pointer fields are meaningful for pointer and wheel
// events; `scroll_x`/`scroll_y` are the platform wheel delta on a Wheel event and the applied
// scroll delta on a Scroll event. Both use the web sign (positive scroll_y scrolls content down).
// `pointer_kind` mirrors the normalized device kind and defaults to mouse, so handlers that do not
// care see the old behavior.
struct Event {
    EventType type = EventType::PointerDown;
    float x = 0;
    float y = 0;
    EventPhase phase = EventPhase::Target;
    bool handled = false;
    // `mutable` because a generated handler asks to stop propagation through the read-only event
    // a binding receives (ADR-100); nothing else about that event is writable.
    mutable bool stopped = false;
    // The computed `direction` of the node whose generated binding reads this copy is `rtl`
    // (`run_bindings_in_node_space`); false on the scene event a native listener sees.
    bool rtl = false;
    std::uint32_t key = 0;
    Modifier modifiers = Modifier::None;
    std::uint32_t text_codepoint = 0;
    bool repeat = false;
    // Meaningful for EventType::VolumeKey only.
    VolumeDirection volume_direction = VolumeDirection::Up;
    PointerButton button = PointerButton::None;
    std::uint32_t pointer_id = 0;
    PointerKind pointer_kind = PointerKind::Mouse;
    float scroll_x = 0;
    float scroll_y = 0;
    // Scroll payload, meaningful for EventType::Scroll only: the container's resulting offset and
    // the viewport/content metrics captured when the scene emitted the event. `scroll_event_info`
    // maps them to the generated `ScrollEventInfo` record. Zero for every other event type.
    float scroll_offset_x = 0;
    float scroll_offset_y = 0;
    float scroll_viewport_width = 0;
    float scroll_viewport_height = 0;
    float scroll_content_width = 0;
    float scroll_content_height = 0;
    // Extent of the bound node's box (issue #1729): the border-box width/height the last layout
    // pass wrote, filled by `run_bindings_in_node_space` on the node-space copy a generated
    // binding receives (zero on the scene event a native listener sees, and for a node that
    // never had a layout). `pointer_event_info`/`click_event`/`long_press_event_info` map them
    // to `width`/`height`, the denominator of the node-local `x`/`y` beside them, so a handler
    // can normalize synchronously (`e.x / e.width`) with no state round trip. The pair fills
    // the padding after `scroll_content_height`; `pressure` moves to the tail hole below so
    // `sizeof(Event)` does not grow.
    float box_width = 0;
    float box_height = 0;
    double timestamp_s = 0;
    // Meaningful for EventType::LongPress only: how long the press had been held (seconds) when
    // the long press fired. Fits the padding after `timestamp_s`, so `sizeof(Event)` is unchanged.
    float hold_duration_s = 0;
    bool is_primary = false;
    // `mutable` for the same reason as `stopped` above: a generated handler asks to suppress
    // the default action (issue #1327) through the read-only event a binding receives, and the
    // adapter writes the flag back onto the scene event exactly like `stopped`.
    mutable bool prevent_default = false;
    // Meaningful for EventType::Click only.
    ClickSource click_source = ClickSource::Pointer;
    // Meaningful for EventType::ContextMenu only (issue #1327): true when Shift+F10 or the Menu key
    // asked for the menu at the focused node, false for a secondary-button press and a touch
    // long-press. One byte beside `click_source` so `sizeof(Event)` does not grow.
    bool keyboard_triggered = false;
    // The request position in scene coordinates for EventType::ContextMenu (issue #1327): the
    // press point, or the node's world-bounds centre for a keyboard request. `x`/`y` above stay
    // in scene space too for the pre-binding dispatch, but generated bindings receive a copy
    // mapped into their node's box space (`run_bindings_in_node_space`), which cannot recover
    // the scene point an `<Overlay anchorPoint>` is placed at (window logical px). These two
    // floats ride the four padding bytes before `text` (offset 92..96) so `sizeof(Event)` does
    // not grow and the size invariant in `input_text_tests` still holds.
    float scene_x = 0;
    float scene_y = 0;
    // IME/text payload: UTF-8 bytes plus the UTF-8 byte selection range. The bytes are BORROWED
    // (`text`/`text_size`), never copied: the producer keeps the storage alive for the synchronous
    // dispatch, which is the only time any handler runs. This used to be a 256-byte inline
    // `std::array<char, kMaxEditTextBytes>`, which every scene event paid for whether or not it
    // carried text - and events are stack-built in the input path and copied through
    // capture/bubble, so the buffer dominated the copy cost of a pointer move
    // (docs/architecture/god-type-audit-v1.md section 4.2).
    //
    // `text_truncated` stays meaningful for a producer that had to cut its payload; the scene no
    // longer truncates on its own because it no longer owns a buffer.
    const char* text = nullptr;
    std::uint32_t text_size = 0;
    bool text_truncated = false;
    // Half-open UTF-8 byte offsets: into the full text for `TextChange`, into the borrowed payload
    // for the IME/EditText events (the HAL converts the platform's UTF-16 caret).
    std::uint32_t selection_start = 0;
    std::uint32_t selection_end = 0;
    // Borrowed full-text view used by `TextChange`: points into the edit buffer and is only valid
    // for the duration of the dispatch. Historically this superseded the bounded inline copy; now
    // it is simply the unbounded variant of the borrowed payload above, kept because `TextChange`
    // carries the whole buffer rather than a truncated prefix.
    //
    // Issue #1861: a gesture EventType borrows the arena's `GestureEvent` in the same slot through
    // a union (gesture events never carry text), so `sizeof(Event)` stays 144. The pointer is valid
    // only for the synchronous dispatch, like the text payload; the converted `GestureEventInfo`
    // copies every value out.
    union {
        const char* text_view = nullptr;
        const GestureEvent* gesture;
    };
    std::uint32_t text_view_size = 0;
    // The platform pressure of a pointer event, moved to the tail hole after `text_view_size`
    // (issue #1729) so the `box_width`/`box_height` pair above could fill the hole after
    // `scroll_content_height` without growing `sizeof(Event)`.
    float pressure = 0;

    // Const so generated handler code, which only sees `const Event&`, can end the dispatch after
    // the current node's bindings (`e.stopPropagation()`, ADR-100).
    void stop_propagation() const noexcept {
        stopped = true;
    }

    // Sets the borrowed text payload. The caller must keep `value`'s storage alive and unmoved
    // until the dispatch returns (an `InputEvent` member, a buffer that is not mutated during the
    // dispatch, or a string literal). Prefer this over assigning `text`/`text_size` by hand so the
    // truncation flag stays consistent.
    void set_text(std::string_view value) {
        text = value.data();
        text_size = static_cast<std::uint32_t>(value.size());
        text_truncated = false;
    }

    // The borrowed IME/committed-text payload, empty when the event carries none.
    [[nodiscard]] std::string_view text_bytes() const {
        return text == nullptr ? std::string_view{} : std::string_view(text, text_size);
    }
};

} // namespace tessera::ui
