// SPDX-License-Identifier: MIT
//
// The runtime element manifest (docs/specs/custom-elements-v1.md section 3): the CPU-slice
// descriptor one custom element is instantiated from. It mirrors the compiler reader's schema
// (`tools/codegen/elements_manifest.hpp` parses `ui/elements.json` for registry generation) field
// for field where the runtime needs it - id, cppClass spelling, props, events, input flags,
// focusable, semantics defaults, test capabilities - and carries the render fields (pipeline,
// composition, formats, shader names) as validated-but-unused data for the render slice. There is
// deliberately no JSON reader here: the generated registry (slice 6) builds these structs from the
// parsed compiler table, and `validate` re-checks every field because the manifest is untrusted
// project input (section 12) even after the compiler read it.
//
// `optional<PropertyValue>` defaults: the parsed compiler table records only present/absent for
// `default`, so a required prop (no default) stays required at runtime. Min/max bounds are carried
// for float/int props (the spec example declares them) and enforced by PropertyBag validation.

#pragma once

#include "tessera/element/property_value.hpp"
#include "tessera/ui/boundary/error.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::element {

struct PropSchema {
    std::string name;
    PropType type = PropType::Float;
    std::optional<PropertyValue> default_value; // nullopt = required
    std::optional<double> min_value;            // float/int props only
    std::optional<double> max_value;

    [[nodiscard]] bool required() const {
        return !default_value.has_value();
    }
};

// One custom-event field: a scalar/vector payload type, optionally an array of it (`int[]`).
// Arrays are stored as a count plus the element kind; the recorder copies the element values.
struct PayloadField {
    std::string name;
    PropType type = PropType::Int; // element kind (no resources, mat4 or arrays inside arrays)
    bool is_array = false;
};

struct EventSchema {
    std::string name;
    std::vector<PayloadField> payload;
};

// The input kinds an element declares (spec section 3 `input`, section 8).
enum class InputKind : std::uint8_t {
    Pointer,
    Wheel,
    Key,
    Text,
    Gamepad,
};

[[nodiscard]] std::string_view input_kind_name(InputKind kind);
[[nodiscard]] std::optional<InputKind> input_kind_from_name(std::string_view name);

enum class RenderComposition : std::uint8_t {
    Offscreen,
    Inline,
};

enum class RenderMode : std::uint8_t {
    OnDemand,
    Continuous,
};

// Static accessibility defaults (spec section 10); `on_semantics` refines these at runtime.
// `value` is the element-reported value text the a11y tree fills only where the node has no value
// of its own (spec section 10, slice 4); it defaults empty like the others and never seeds from a
// prop - the element (or this manifest default) states it.
struct SemanticsDefaults {
    std::string role;
    std::string name;
    std::string value;
    std::string description;
};

// Test capabilities (spec section 11); the runtime slice reads `snapshot` only.
struct TestCapabilities {
    bool unit = false;
    bool structural = false;
    bool golden = false;
    bool snapshot = false;
};

struct ElementManifest {
    std::string id;        // dotted identifier (`Gauge`, `acme.Gauge`)
    std::string cpp_class; // kept as data; the registry maps the id, never parses this
    std::string source;    // project-relative path inside `ui/`; validated, unused at runtime
    std::vector<PropSchema> props;
    std::vector<EventSchema> events;
    std::vector<InputKind> input;
    bool focusable = false;
    SemanticsDefaults semantics;
    std::vector<std::string> shaders;
    std::string pipeline_shader; // must name an entry of `shaders`
    std::string pipeline_topology = "triangle_list";
    std::string pipeline_depth_compare;
    std::string pipeline_cull;
    std::string pipeline_blend;
    bool pipeline_depth_test = false;
    bool pipeline_depth_write = false;
    RenderComposition composition = RenderComposition::Offscreen;
    RenderMode render_mode = RenderMode::OnDemand;
    std::string color_format = "rgba8_unorm";
    std::string depth_format;
    std::uint32_t samples = 1;
    std::uint32_t max_pixel_width = 4096;
    std::uint32_t max_pixel_height = 4096;
    TestCapabilities test;
    std::vector<std::string> platforms; // empty = all platforms

    [[nodiscard]] const PropSchema* find_prop(std::string_view name) const;
    [[nodiscard]] const EventSchema* find_event(std::string_view name) const;
    [[nodiscard]] bool wants_input(InputKind kind) const;
};

// Validate the descriptor itself (spec section 12): id grammar (owns the compiler spelling rules
// rather than linking the codegen CLI), class/source spellings, duplicate prop/event names,
// known prop and payload types, default-value kind agreement, bounds order, resource defaults
// nonzero, pipeline shader membership. First problem wins; codes are
// `TESSERA_ELEMENT_MANIFEST_*`, matching the compiler reader's vocabulary.
[[nodiscard]] std::expected<void, ui::boundary::Error>
validate_manifest(const ElementManifest& manifest);

} // namespace tessera::element
