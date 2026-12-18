// SPDX-License-Identifier: MIT

#pragma once

#include <string>
#include <string_view>
#include <vector>

// The custom-element manifest data lowering needs (docs/specs/custom-elements-v1.md section 4):
// the element id, its props, events with payload fields and declared input kinds. The codegen
// driver converts the parsed `ui/elements.json` table (`ElementEntry`) into these specs; tests may
// build them directly. The IR records the payload fields as a declared record type named by
// `custom_event_record_name`, and lowering checks TSX `<CustomElement>` usage against this data.
namespace tessera::compiler::lowering {

struct CustomElementPropSpec {
    std::string name;
    std::string type; // `bool`, `int`, `float`, `string`, `color`, `vec2`, ... (spec section 3)
    bool required = false;
};

struct CustomElementPayloadFieldSpec {
    std::string name;
    std::string type; // a scalar/vector type, optionally with a trailing `[]`
};

struct CustomElementEventSpec {
    std::string name;
    std::vector<CustomElementPayloadFieldSpec> payload;
};

struct CustomElementSpec {
    std::string id; // dotted identifier (`Gauge`, `acme.Gauge`)
    std::vector<CustomElementPropSpec> props;
    std::vector<CustomElementEventSpec> events;
    std::vector<std::string> input; // pointer, wheel, key, text, gamepad
};

// The manifest event `select` is the JSX handler attribute `onSelect` (spec section 4).
[[nodiscard]] std::string custom_event_handler_name(std::string_view event_name);

// The generic input handler attribute `onPointer` / `onKey` / `onWheel` / `onText` / `onGamepad`
// names the manifest `input` kind (`pointer`, `key`, `wheel`, `text`, `gamepad`); empty otherwise.
[[nodiscard]] std::string_view custom_input_kind(std::string_view handler_name);

// The generated payload record type of the generic input handlers: `ElementEvent`, shared by
// every manifest input kind and every element (spec section 4 and the JSX intrinsics table).
inline constexpr std::string_view kElementEventRecordName = "ElementEvent";

// The IR record type name of one manifest event's payload:
// `CustomElement_<sanitized element id>_<event>`. Empty when the event has no payload fields.
[[nodiscard]] std::string custom_event_record_name(std::string_view element_id,
                                                   std::string_view event_name);

// The IR type of one payload field's manifest spelling (`int` -> `int`, `vec2[]` -> `list<vec2>`).
[[nodiscard]] std::string custom_payload_ir_type(std::string_view manifest_type);

} // namespace tessera::compiler::lowering
