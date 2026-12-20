// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The `elements.json` reader of docs/specs/custom-elements-v1.md section 3: the full manifest
// contract (props/events/defaults, input, semantics, shaders/pipeline, render, test, platforms)
// plus the generated `elements.d.ts` typings and the generated registry
// (`elements.g.hpp`/`elements.g.cpp`). It touches no file. ADR-082 slice 3 feeds it the project's
// manifest and each add-on's.
namespace tessera::compiler::codegen::cli::internal {

struct ElementProp {
    std::string name;
    std::string type;      // a prop type of the spec: `bool`, `int`, `vec3`, `texture`, ...
    bool required = false; // no `default` in the manifest
    // The C++ `tessera::element::PropertyValue` factory expression of the default, empty when the
    // prop is required. Kept as source text so `elements_manifest` stays independent of the runtime
    // element headers, which the codegen driver does not link.
    std::string default_cpp;
    std::optional<double> min_value; // float/int props only
    std::optional<double> max_value;
};

struct ElementEvent {
    std::string name;
    std::vector<std::pair<std::string, std::string>> payload; // field name -> payload type
};

// One vertex attribute of a resolved add-on shader (docs/specs/shader-manifest-v1.md section 3),
// packed in ascending location order: offsets follow the declared formats because the manifest
// records locations/formats/semantics but no explicit offsets or stride. The registry writer emits
// these into `ElementManifest::shader_pipeline`, the layout the element's pipeline uses.
struct ResolvedVertexAttribute {
    std::uint32_t location = 0;
    std::uint32_t offset = 0;
    std::string format;
    std::string semantic;
};

// An `elements.json` shader reference resolved against an add-on shader table (issue #1137): the
// driver fills this after validation, and the registry writer emits the add-on symbols it names.
// Absent when the element's pipeline shader is a framework id (no dot) or when the manifest is
// only parsed (the unit tests that build entries by hand).
struct ElementShaderBinding {
    std::string shader_id;    // reverse-DNS add-on id (`acme.uvgradient`), as written
    std::string identifier;   // `add_on_shader_identifier(shader_id)` (`acme_uvgradient`)
    int vertex_source = -1;   // index into the entry's `vulkan_sources`, -1 when absent
    int fragment_source = -1; // index into the entry's `vulkan_sources`, -1 when absent
    // The entry's `sources.webgpu` module and its manifest entry points (the `kWgslModules`
    // shape), emitted for the WebGPU lane. `has_webgpu` is false for a Vulkan-only element, whose
    // `platforms` excludes `webgpu`; the generated registry then leaves the WGSL fields empty.
    bool has_webgpu = false;
    std::string vertex_entry;
    std::string fragment_entry;
    std::uint32_t push_constant_size = 0;
    std::uint32_t vertex_stride = 0;
    std::vector<ResolvedVertexAttribute> vertex_attributes;
};

struct ElementEntry {
    std::string id;
    std::string cpp_class;
    std::string source;
    std::vector<ElementProp> props;
    std::vector<ElementEvent> events;
    std::vector<std::string> input; // pointer, wheel, key, text, gamepad
    bool focusable = false;
    std::string semantics_role;
    std::string semantics_name;
    std::string semantics_value;
    std::string semantics_description;
    std::vector<std::string> shaders;
    std::string pipeline_shader;
    // Resolved add-on pipeline shader (issue #1137); nullopt when the reference is a framework id.
    std::optional<ElementShaderBinding> shader_binding;
    std::string pipeline_topology = "triangle_list";
    std::string pipeline_depth_compare;
    std::string pipeline_cull;
    std::string pipeline_blend;
    bool pipeline_depth_test = false;
    bool pipeline_depth_write = false;
    std::string render_composition = "offscreen";
    std::string render_mode = "onDemand";
    std::string render_color_format = "rgba8_unorm";
    std::string render_depth_format;
    std::uint32_t render_samples = 1;
    std::uint32_t render_max_pixel_width = 4096;
    std::uint32_t render_max_pixel_height = 4096;
    bool test_unit = false;
    bool test_structural = false;
    bool test_golden = false;
    bool test_snapshot = false;
    std::vector<std::string> platforms;
};

struct ElementsError {
    std::string code; // `TESSERA_ELEMENT_MANIFEST_*`
    std::string message;
};

// The first problem wins. Codes: `_SYNTAX` (not JSON, wrong shape, missing field), `_VERSION`
// (`elementsVersion` is not 1), `_TYPE` (a prop or payload type outside the spec), `_DUPLICATE`
// (a repeated element id, or a repeated prop or event name inside one element).
[[nodiscard]] std::expected<std::vector<ElementEntry>, ElementsError>
parse_elements_manifest(std::string_view text);

// `elements.d.ts`: the typed props and events of every element, keyed by id, and one
// `CustomElement` declaration that checks `element` against them. Deterministic text, no I/O;
// `elements` order is kept (project first, then add-ons in `packages` order).
[[nodiscard]] std::string write_elements_typings(const std::vector<ElementEntry>& elements);

// `elements.g.hpp` / `elements.g.cpp`: the compile-time factory registry of section 2. The header
// declares `manifests()` (the validated descriptor table built from the parsed entries) and
// `register_factories(registry)` (id -> factory, in manifest order) inside
// `<module>::gen::elements`; the source includes each element's `source` translation unit and
// defines the factories. Deterministic text, no I/O; element order is kept.
[[nodiscard]] std::string write_elements_registry_header(std::string_view module_name,
                                                         const std::vector<ElementEntry>& elements);
[[nodiscard]] std::string write_elements_registry(std::string_view module_name,
                                                  const std::vector<ElementEntry>& elements);

} // namespace tessera::compiler::codegen::cli::internal
