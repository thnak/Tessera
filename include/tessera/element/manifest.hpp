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
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/boundary/error.hpp"

#include <cstddef>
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
    Pinch,
    Rotate,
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

// One add-on shader's embedded WGSL program (issue #1137, the `kWgslModules` shape of
// `docs/specs/shader-manifest-v1.md` section 7): the module text and the manifest's entry points.
// The WebGPU lane registers this program under the pipeline's `shader_id` with
// `webgpu::ShaderRegistry`, exactly as the generated `register_wgsl_shaders` does for the add-on
// table; `pipeline_desc` then resolves it through the backend's ordinary `shader_id` lookup. Empty
// `source` means the element is Vulkan-only (its `platforms` excludes `webgpu`).
struct ElementWgslProgram {
    std::string_view source;
    std::string_view vertex_entry = "main";
    std::string_view fragment_entry = "main";

    [[nodiscard]] bool empty() const noexcept {
        return source.empty();
    }
};

// The resolved add-on shader of an element (issue #1137): the generated registry fills these
// from `<module>_add_on_shaders.hpp`, so an element's pipeline names the add-on's SPIR-V module
// through the ordinary `rhi::PipelineDesc` path - no runtime shader compilation and no parallel
// descriptor. Empty `shader_id` and null words mean the element names a framework shader (or the
// binding was not resolved by the compiler); `pipeline_desc` then leaves the shader fields empty
// for the element to fill itself.
struct ElementShaderPipeline {
    std::string shader_id; // reverse-DNS add-on id (`acme.uvgradient`), from the shader manifest
    const std::uint32_t* vertex_spirv = nullptr;
    std::size_t vertex_spirv_bytes = 0;
    const std::uint32_t* fragment_spirv = nullptr;
    std::size_t fragment_spirv_bytes = 0;
    // The referenced shader entry's vertex layout, packed in ascending location order by the
    // compiler (the manifest declares locations/formats/semantics, not offsets or stride).
    std::vector<rendering::rhi::VertexAttribute> vertex_attributes;
    std::uint32_t vertex_stride = 0;
    std::uint32_t push_constant_size = 0;
    // The WebGPU twin of the same reference (empty for a Vulkan-only element).
    ElementWgslProgram webgpu;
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
    // Resolved add-on shader (issue #1137); default-empty when the pipeline names a framework id.
    ElementShaderPipeline shader_pipeline;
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

// The `rhi::PipelineDesc` of the element's declared pipeline state (issue #1137, spec sections
// 6-7): the resolved add-on SPIR-V id/words/vertex layout from `shader_pipeline`, plus topology,
// blend, cull, depth and formats from the manifest. The element creates its pipeline with the
// ordinary `rhi::Device::create_pipeline` path - the descriptor is the existing convention, not a
// parallel one. The result borrows `manifest` (the `shader_id` view and the attribute array point
// into it), so it is only valid while `manifest` is alive. A framework shader reference
// (`shader_pipeline` empty) yields a descriptor with empty shader fields for the element to fill.
[[nodiscard]] rendering::rhi::PipelineDesc pipeline_desc(const ElementManifest& manifest);

} // namespace tessera::element
