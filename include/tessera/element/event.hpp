// SPDX-License-Identifier: MIT
//
// Element-local input and custom-event recording (spec section 8, shapes only in slice 1). The
// host drives `CustomElement::on_event` in the scene-input slice; this slice defines the shapes it
// will route and the dispatch sink the element writes into: custom events are copied (never
// borrowed), pointer capture and focus requests are recorded, and `stop_propagation` is folded
// into the returned `EventResult`. The per-call recorder resets at each dispatch, so the record
// never grows across events; a host that wants the history reads it between dispatches (the tests
// do). Element-local payloads reuse `PropertyValue` (scalars/vectors plus arrays via
// `PropertyValue` sequences in `EventPayload::fields`).

#pragma once

#include "tessera/element/frame_info.hpp"
#include "tessera/element/property_value.hpp"
#include "tessera/ui/gesture.hpp"
#include "tessera/ui/input.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::element {

enum class EventResult : std::uint8_t {
    Ignored,
    Handled,
    HandledAndStop,
};

// One normalized input event in element-local coordinates (spec section 8). `part_id` is the
// hit-test part refined by `CustomElement::hit_test_part` (0 = the element itself).
struct ElementEvent {
    ui::InputEvent event;
    float local_x = 0.0f;
    float local_y = 0.0f;
    std::uint32_t part_id = 0;
    FrameInfo frame;
};

// A recognized two-finger gesture handed to `CustomElement::on_gesture` (spec section 8, issue
// #1861): only `GestureKind::Pinch` and `Rotate`, for an element whose manifest declares that
// input. The midpoint is in element-local coordinates; `scale` and `rotation` are cumulative from
// the start of the gesture (distance / start distance, radians) and the velocity is the midpoint's,
// in logical px/s. A `Canceled` phase ends the gesture like `Ended`, without committing it.
struct ElementGestureEvent {
    ui::GestureKind kind = ui::GestureKind::Pinch;
    ui::GesturePhase phase = ui::GesturePhase::Began;
    float local_x = 0.0f;
    float local_y = 0.0f;
    float velocity_x = 0.0f;
    float velocity_y = 0.0f;
    float scale = 1.0f;
    float rotation = 0.0f;
    ui::PointerKind pointer_kind = ui::PointerKind::Touch;
    std::uint32_t part_id = 0;
    FrameInfo frame;
};

// One copied custom event: the manifest event name plus its typed field values in schema order.
struct EmittedEvent {
    std::string name;
    std::vector<PropertyValue> fields;
};

// The dispatch sink handed to `on_event`. Slice 1 records; the scene bridge (slice 3) schema-checks
// emitted payloads against the manifest before delivery to JSX bindings, and wires
// capture/focus/stop/prevent_default to scene runtime state. `emit` validates nothing (the
// recorder is a plain log).
class CustomEventDispatch {
public:
    CustomEventDispatch() = default;

    CustomEventDispatch(const CustomEventDispatch&) = delete;
    CustomEventDispatch& operator=(const CustomEventDispatch&) = delete;

    void emit(std::string name, std::vector<PropertyValue> fields);
    void capture_pointer(std::uint32_t pointer_id);
    void release_pointer(std::uint32_t pointer_id);
    void request_focus();
    void prevent_default();
    void stop_propagation();

    [[nodiscard]] const std::vector<EmittedEvent>& emitted() const {
        return emitted_;
    }
    [[nodiscard]] const std::vector<std::uint32_t>& captures() const {
        return captures_;
    }
    [[nodiscard]] const std::vector<std::uint32_t>& releases() const {
        return releases_;
    }
    [[nodiscard]] bool focus_requested() const {
        return focus_requested_;
    }
    [[nodiscard]] bool default_prevented() const {
        return default_prevented_;
    }
    [[nodiscard]] bool propagation_stopped() const {
        return propagation_stopped_;
    }
    void reset();

private:
    std::vector<EmittedEvent> emitted_;
    std::vector<std::uint32_t> captures_;
    std::vector<std::uint32_t> releases_;
    bool focus_requested_ = false;
    bool default_prevented_ = false;
    bool propagation_stopped_ = false;
};

// Test-command arguments (spec section 11.5): a bag of named scalar values, borrowed by the call.
using TestArgs = std::vector<std::pair<std::string, PropertyValue>>;

[[nodiscard]] std::optional<PropertyValue> test_arg(const TestArgs& args, std::string_view name);

} // namespace tessera::element
