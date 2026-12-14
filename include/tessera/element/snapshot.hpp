// SPDX-License-Identifier: MIT
//
// The plain-data snapshot of one element instance (spec section 11.5 minus the GPU statistics,
// which arrive with the render slice): the element id, the host lifecycle state, the last hit-test
// part, the disabled error text, the last custom event name, and the element's own state as
// name/value pairs. Values render through `snapshot_value_text` - a fixed, deterministic formatting
// (shortest round-trip floats) so structural tests can assert on text (section 11.2).

#pragma once

#include "tessera/element/property_value.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::element {

enum class ElementState : std::uint8_t {
    Detached, // never attached, or detached after a clean detach
    Attached, // live
    Parked,   // attached but updates suppressed (scene-level park, ADR-087)
    Disabled, // a call failed; instance kept only so detach can run, everything else no-ops
};

[[nodiscard]] std::string_view element_state_name(ElementState state);

// `kind` is the manifest spelling (`float`, ...); `text` is the deterministic rendering.
struct SnapshotField {
    std::string name;
    std::string kind;
    std::string text;
};

struct CustomElementSnapshot {
    std::string element_id;
    ElementState state = ElementState::Detached;
    std::uint32_t part_id = 0;
    std::string error; // disabled reason when state == Disabled/errored
    std::string last_event;
    std::vector<SnapshotField> fields;
};

// Deterministic text for one value: integers plain, floats shortest round-trip (`std::to_chars`),
// vectors/matrices `[a, b, ...]`, strings raw, resources `resource:<id>`.
[[nodiscard]] std::string snapshot_value_text(const PropertyValue& value);

} // namespace tessera::element
