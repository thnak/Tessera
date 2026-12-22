// SPDX-License-Identifier: MIT

// The generated custom-element registry (`elements.g.hpp` / `elements.g.cpp`); see
// elements_manifest.hpp and docs/specs/custom-elements-v1.md section 2. The generated source is a
// compile-time factory table: it includes the element source translation units named by the
// manifest and defines `manifests()` and `register_factories()` in `<module>::gen::elements`.

#include "elements_manifest.hpp"
#include "elements_manifest_internal.hpp"
#include "tessera/compiler/spelling.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {
namespace {

// A small indenting writer shared by the header and source emitters (the CLI has no CppWriter).
struct Writer {
    std::string text;
    std::string indent;

    void line(std::string_view value) {
        text.append(indent);
        text.append(value);
        text.push_back('\n');
    }
};

std::string quote(std::string_view text) {
    return spelling::cpp_string_literal(text);
}

std::string namespace_prefix(std::string_view module_name) {
    return "namespace " + std::string(module_name) + "::gen::elements";
}

std::string type_enum(std::string_view type) {
    if (type == "bool") {
        return "tessera::element::PropType::Bool";
    }
    if (type == "int") {
        return "tessera::element::PropType::Int";
    }
    if (type == "float") {
        return "tessera::element::PropType::Float";
    }
    if (type == "string") {
        return "tessera::element::PropType::String";
    }
    if (type == "color") {
        return "tessera::element::PropType::Color";
    }
    if (type == "vec2") {
        return "tessera::element::PropType::Vec2";
    }
    if (type == "vec3") {
        return "tessera::element::PropType::Vec3";
    }
    if (type == "vec4") {
        return "tessera::element::PropType::Vec4";
    }
    if (type == "mat4") {
        return "tessera::element::PropType::Mat4";
    }
    if (type == "texture") {
        return "tessera::element::PropType::Texture";
    }
    if (type == "buffer") {
        return "tessera::element::PropType::Buffer";
    }
    return "tessera::element::PropType::Node";
}

std::string input_enum(std::string_view input) {
    if (input == "wheel") {
        return "tessera::element::InputKind::Wheel";
    }
    if (input == "key") {
        return "tessera::element::InputKind::Key";
    }
    if (input == "text") {
        return "tessera::element::InputKind::Text";
    }
    if (input == "gamepad") {
        return "tessera::element::InputKind::Gamepad";
    }
    if (input == "pinch") {
        return "tessera::element::InputKind::Pinch";
    }
    if (input == "rotate") {
        return "tessera::element::InputKind::Rotate";
    }
    return "tessera::element::InputKind::Pointer";
}

// The payload type enum for one event field; `type_name_only` strips a trailing `[]` first.
std::string payload_type_enum(std::string_view type) {
    return type_enum(type_name_only(type));
}

void emit_props(Writer& writer, const ElementEntry& element) {
    for (const ElementProp& prop : element.props) {
        writer.line("{");
        writer.indent = "    ";
        writer.line("tessera::element::PropSchema prop;");
        writer.line("prop.name = " + quote(prop.name) + ";");
        writer.line("prop.type = " + type_enum(prop.type) + ";");
        if (!prop.required) {
            writer.line("prop.default_value = " + prop.default_cpp + ";");
        }
        if (prop.min_value) {
            writer.line("prop.min_value = " + cpp_double_literal(*prop.min_value) + ";");
        }
        if (prop.max_value) {
            writer.line("prop.max_value = " + cpp_double_literal(*prop.max_value) + ";");
        }
        writer.line("element.props.push_back(std::move(prop));");
        writer.indent = "    ";
        writer.line("}");
    }
}

void emit_events(Writer& writer, const ElementEntry& element) {
    for (const ElementEvent& event : element.events) {
        writer.line("{");
        writer.indent = "    ";
        writer.line("tessera::element::EventSchema schema;");
        writer.line("schema.name = " + quote(event.name) + ";");
        for (const auto& [field, type] : event.payload) {
            const bool array = type.ends_with("[]");
            writer.line("schema.payload.push_back(tessera::element::PayloadField{" + quote(field) +
                        ", " + payload_type_enum(type) + ", " + (array ? "true" : "false") + "});");
        }
        writer.line("element.events.push_back(std::move(schema));");
        writer.indent = "    ";
        writer.line("}");
    }
}

// The `rhi::VertexFormat` of a shader-manifest vertex format (docs/specs/shader-manifest-v1.md
// section 9); the schema has already rejected anything else.
std::string vertex_format_enum(std::string_view format) {
    if (format == "float") {
        return "tessera::rendering::rhi::VertexFormat::Float";
    }
    if (format == "float2") {
        return "tessera::rendering::rhi::VertexFormat::Float2";
    }
    if (format == "float3") {
        return "tessera::rendering::rhi::VertexFormat::Float3";
    }
    if (format == "float4") {
        return "tessera::rendering::rhi::VertexFormat::Float4";
    }
    if (format == "ubyte4norm") {
        return "tessera::rendering::rhi::VertexFormat::UByte4Norm";
    }
    return "tessera::rendering::rhi::VertexFormat::UInt";
}

// The resolved add-on pipeline (issue #1137): the generated registry names the add-on header's
// `kShaderId_<id>` and `kSpirv_<id>_<source>` symbols, so the element's draw uses the referenced
// SPIR-V module through `rhi::PipelineDesc` - the same path every other pipeline uses.
void emit_shader_pipeline(Writer& writer, const ElementEntry& entry, std::string_view add_on_ns) {
    if (!entry.shader_binding) {
        return;
    }
    const ElementShaderBinding& binding = *entry.shader_binding;
    const std::string ns = "::" + std::string(add_on_ns) + "::";
    const std::string ident = binding.identifier;
    writer.line("{");
    writer.indent = "    ";
    writer.line("tessera::element::ElementShaderPipeline shader;");
    writer.line("shader.shader_id = " + ns + "kShaderId_" + ident + ";");
    writer.line("shader.vertex_spirv = " + ns + "kSpirv_" + ident + "_" +
                std::to_string(binding.vertex_source) + ";");
    writer.line("shader.vertex_spirv_bytes = sizeof(" + ns + "kSpirv_" + ident + "_" +
                std::to_string(binding.vertex_source) + ");");
    writer.line("shader.fragment_spirv = " + ns + "kSpirv_" + ident + "_" +
                std::to_string(binding.fragment_source) + ";");
    writer.line("shader.fragment_spirv_bytes = sizeof(" + ns + "kSpirv_" + ident + "_" +
                std::to_string(binding.fragment_source) + ");");
    if (binding.has_webgpu) {
        // The WebGPU lane resolves the same reference to the add-on header's embedded WGSL module
        // and the manifest's entry points (the `kWgslModules` shape, issue #1137). The element
        // registers it with `webgpu::ShaderRegistry` under `shader_id`, so `pipeline_desc` needs no
        // backend-specific branch: the WebGPU pipeline looks the id up (ADR-049).
        writer.line("shader.webgpu.source = " + ns + "kWgsl_" + ident + ";");
        writer.line("shader.webgpu.vertex_entry = " + quote(binding.vertex_entry) + ";");
        writer.line("shader.webgpu.fragment_entry = " + quote(binding.fragment_entry) + ";");
    }
    writer.line("shader.push_constant_size = " + std::to_string(binding.push_constant_size) + "U;");
    writer.line("shader.vertex_stride = " + std::to_string(binding.vertex_stride) + "U;");
    if (!binding.vertex_attributes.empty()) {
        writer.line("shader.vertex_attributes = {");
        writer.indent = "        ";
        for (const ResolvedVertexAttribute& attribute : binding.vertex_attributes) {
            writer.line("tessera::rendering::rhi::VertexAttribute{" +
                        std::to_string(attribute.location) + "U, " +
                        std::to_string(attribute.offset) + "U, " +
                        vertex_format_enum(attribute.format) + "},");
        }
        writer.indent = "    ";
        writer.line("};");
    }
    writer.line("element.shader_pipeline = std::move(shader);");
    writer.indent = "    ";
    writer.line("}");
}

void emit_manifest(Writer& writer, const ElementEntry& entry, std::string_view add_on_ns) {
    writer.line("{");
    writer.indent = "    ";
    writer.line("tessera::element::ElementManifest element;");
    writer.line("element.id = " + quote(entry.id) + ";");
    writer.line("element.cpp_class = " + quote(entry.cpp_class) + ";");
    writer.line("element.source = " + quote(entry.source) + ";");
    emit_props(writer, entry);
    emit_events(writer, entry);
    for (const std::string& input : entry.input) {
        writer.line("element.input.push_back(" + input_enum(input) + ");");
    }
    if (entry.focusable) {
        writer.line("element.focusable = true;");
    }
    if (!entry.semantics_role.empty()) {
        writer.line("element.semantics.role = " + quote(entry.semantics_role) + ";");
    }
    if (!entry.semantics_name.empty()) {
        writer.line("element.semantics.name = " + quote(entry.semantics_name) + ";");
    }
    if (!entry.semantics_value.empty()) {
        writer.line("element.semantics.value = " + quote(entry.semantics_value) + ";");
    }
    if (!entry.semantics_description.empty()) {
        writer.line("element.semantics.description = " + quote(entry.semantics_description) + ";");
    }
    for (const std::string& shader : entry.shaders) {
        writer.line("element.shaders.push_back(" + quote(shader) + ");");
    }
    writer.line("element.pipeline_shader = " + quote(entry.pipeline_shader) + ";");
    if (entry.pipeline_topology != "triangle_list") {
        writer.line("element.pipeline_topology = " + quote(entry.pipeline_topology) + ";");
    }
    if (!entry.pipeline_depth_compare.empty()) {
        writer.line("element.pipeline_depth_compare = " + quote(entry.pipeline_depth_compare) +
                    ";");
    }
    if (!entry.pipeline_cull.empty()) {
        writer.line("element.pipeline_cull = " + quote(entry.pipeline_cull) + ";");
    }
    if (!entry.pipeline_blend.empty()) {
        writer.line("element.pipeline_blend = " + quote(entry.pipeline_blend) + ";");
    }
    if (entry.pipeline_depth_test) {
        writer.line("element.pipeline_depth_test = true;");
    }
    if (entry.pipeline_depth_write) {
        writer.line("element.pipeline_depth_write = true;");
    }
    emit_shader_pipeline(writer, entry, add_on_ns);
    if (entry.render_composition != "offscreen") {
        writer.line("element.composition = tessera::element::RenderComposition::Inline;");
    }
    if (entry.render_mode == "continuous") {
        writer.line("element.render_mode = tessera::element::RenderMode::Continuous;");
    }
    if (entry.render_color_format != "rgba8_unorm") {
        writer.line("element.color_format = " + quote(entry.render_color_format) + ";");
    }
    if (!entry.render_depth_format.empty()) {
        writer.line("element.depth_format = " + quote(entry.render_depth_format) + ";");
    }
    if (entry.render_samples != 1) {
        writer.line("element.samples = " + std::to_string(entry.render_samples) + "U;");
    }
    if (entry.render_max_pixel_width != 4096) {
        writer.line("element.max_pixel_width = " + std::to_string(entry.render_max_pixel_width) +
                    "U;");
    }
    if (entry.render_max_pixel_height != 4096) {
        writer.line("element.max_pixel_height = " + std::to_string(entry.render_max_pixel_height) +
                    "U;");
    }
    if (entry.test_unit) {
        writer.line("element.test.unit = true;");
    }
    if (entry.test_structural) {
        writer.line("element.test.structural = true;");
    }
    if (entry.test_golden) {
        writer.line("element.test.golden = true;");
    }
    if (entry.test_snapshot) {
        writer.line("element.test.snapshot = true;");
    }
    for (const std::string& platform : entry.platforms) {
        writer.line("element.platforms.push_back(" + quote(platform) + ");");
    }
    writer.line("out.push_back(std::move(element));");
    writer.indent = "    ";
    writer.line("}");
}

} // namespace

std::string write_elements_registry_header(std::string_view module_name,
                                           const std::vector<ElementEntry>& elements) {
    (void)elements;
    Writer writer;
    writer.line("// SPDX-License-Identifier: MIT");
    writer.line("// Generated from `ui/elements.json` by tessera_codegen; do not edit.");
    writer.line("// Compile-time custom-element registry of docs/specs/custom-elements-v1.md.");
    writer.line("#pragma once");
    writer.line("#include \"tessera/element/manifest.hpp\"");
    writer.line("#include \"tessera/element/registry.hpp\"");
    writer.line("#include <cstddef>");
    writer.line("#include <vector>");
    writer.line("");
    writer.line(namespace_prefix(module_name) + " {");
    writer.line("");
    writer.line("// The descriptor table of every declared element, in manifest order.");
    writer.line("[[nodiscard]] std::vector<tessera::element::ElementManifest> manifests();");
    writer.line("");
    writer.line("// Register each element's factory under its id; returns the number registered.");
    writer.line("std::size_t register_factories(tessera::element::ElementRegistry& registry);");
    writer.line("");
    writer.line("} // " + namespace_prefix(module_name));
    return writer.text;
}

std::string write_elements_registry(std::string_view module_name,
                                    const std::vector<ElementEntry>& elements) {
    Writer writer;
    const std::string add_on_ns = std::string(module_name) + "_add_on";
    const bool has_add_on_shader = std::ranges::any_of(
        elements, [](const ElementEntry& element) { return element.shader_binding.has_value(); });
    writer.line("// SPDX-License-Identifier: MIT");
    writer.line("// Generated from `ui/elements.json` by tessera_codegen; do not edit.");
    writer.line("#include " + quote("elements.g.hpp"));
    if (has_add_on_shader) {
        // Issue #1137: the resolved pipeline names the add-on shader header's SPIR-V symbols.
        // Both files are written by the same codegen run, so the quote include finds it.
        writer.line("#include " + quote(add_on_ns + "_shaders.hpp"));
    }
    std::unordered_set<std::string> included;
    for (const ElementEntry& element : elements) {
        if (included.insert(element.source).second) {
            writer.line("#include " + quote(element.source));
        }
    }
    writer.line("#include <memory>");
    writer.line("#include <string>");
    writer.line("#include <string_view>");
    writer.line("#include <utility>");
    writer.line("");
    writer.line(namespace_prefix(module_name) + " {");
    writer.line("namespace {");
    writer.line("");
    for (std::size_t index = 0; index < elements.size(); ++index) {
        const std::string name = "make_element_" + std::to_string(index);
        writer.line("std::unique_ptr<tessera::element::CustomElement> " + name + "() {");
        writer.line("    return std::make_unique<" + elements[index].cpp_class + ">();");
        writer.line("}");
        writer.line("");
    }
    if (!elements.empty()) {
        writer.line("struct FactoryEntry {");
        writer.line("    std::string_view id;");
        writer.line("    tessera::element::ElementFactory factory;");
        writer.line("};");
        writer.line("constexpr FactoryEntry kFactories[] = {");
        for (std::size_t index = 0; index < elements.size(); ++index) {
            writer.line("    {" + quote(elements[index].id) + ", &make_element_" +
                        std::to_string(index) + "},");
        }
        writer.line("};");
    }
    writer.line("} // namespace");
    writer.line("");
    writer.line("std::vector<tessera::element::ElementManifest> manifests() {");
    writer.line("    std::vector<tessera::element::ElementManifest> out;");
    writer.line("    out.reserve(" + std::to_string(elements.size()) + ");");
    for (const ElementEntry& element : elements) {
        emit_manifest(writer, element, add_on_ns);
    }
    writer.line("    return out;");
    writer.line("}");
    writer.line("");
    writer.line("std::size_t register_factories(tessera::element::ElementRegistry& registry) {");
    if (elements.empty()) {
        writer.line("    (void)registry;");
        writer.line("    return 0;");
    } else {
        writer.line("    std::size_t count = 0;");
        writer.line("    for (const FactoryEntry& entry : kFactories) {");
        writer.line(
            "        if (registry.register_element(std::string(entry.id), entry.factory)) {");
        writer.line("            ++count;");
        writer.line("        }");
        writer.line("    }");
        writer.line("    return count;");
    }
    writer.line("}");
    writer.line("");
    writer.line("} // " + namespace_prefix(module_name));
    return writer.text;
}

} // namespace tessera::compiler::codegen::cli::internal
