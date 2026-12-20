// SPDX-License-Identifier: MIT
//
// A custom element's `elements.json` shader reference on the WebGPU lane (issue #1137,
// docs/specs/shader-manifest-v1.md section 7). The real codegen CLI runs over the same add-on
// fixture the lavapipe golden uses, so the generated registry resolves `acme.uvgradient` for both
// lanes: SPIR-V words for Vulkan and the embedded WGSL module plus entry points (the
// `kWgslModules` shape) for WebGPU. This test compiles that generated registry and resolves the
// `rhi::PipelineDesc::shader_id` the element creates its pipeline from through
// `webgpu::ShaderRegistry` - the table WebGpuPipeline consults - with no device and no runtime
// shader compilation.
//
// The compile-time rejection of an unknown, cross-add-on or WGSL-less reference is pinned by
// `add_on_element_shader_cli` (TESSERA_ELEMENT_SHADER_UNKNOWN/_OWNER/_WGSL_MISSING); here the
// mapping layer's answer to an id no table entry carries is checked as the empty lookup that makes
// `WebGpuPipeline` report its named pipeline-creation error.

#include "element_wgsl_add_on_shaders.hpp"
#include "elements.g.hpp"
#include "tessera/element/manifest.hpp"
#include "tessera/rendering/webgpu/shader_registry.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string_view>

namespace {

namespace element = tessera::element;
namespace rhi = tessera::rendering::rhi;
namespace webgpu = tessera::rendering::webgpu;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

[[nodiscard]] const element::ElementManifest*
find_element(const std::vector<element::ElementManifest>& manifests, std::string_view id) {
    for (const element::ElementManifest& manifest : manifests) {
        if (manifest.id == id) {
            return &manifest;
        }
    }
    return nullptr;
}

} // namespace

int main() {
    const std::vector<element::ElementManifest> manifests =
        element_wgsl::gen::elements::manifests();
    const element::ElementManifest* uvquad = find_element(manifests, "acme.UVQuad");
    check(uvquad != nullptr, "the fixture's element is in the generated registry");
    if (uvquad == nullptr) {
        tessera::testing::err() << "add_on_element_wgsl: " << failures << " failure(s)\n";
        return 1;
    }

    const element::ElementShaderPipeline& pipeline = uvquad->shader_pipeline;
    check(pipeline.shader_id == "acme.uvgradient",
          "the reverse-DNS reference resolves to the add-on shader id");
    // The native half stays resolved: the same reference names the SPIR-V arrays (the lavapipe
    // golden's path).
    check(pipeline.vertex_spirv != nullptr && pipeline.fragment_spirv != nullptr &&
              pipeline.vertex_stride == 16 && pipeline.vertex_attributes.size() == 2,
          "the native lane keeps its SPIR-V words and packed vertex layout");

    // The WebGPU half: the embedded WGSL module and the manifest's entry points.
    check(!pipeline.webgpu.empty(), "the element carries the add-on's WGSL module");
    check(pipeline.webgpu.vertex_entry == "vs_main" && pipeline.webgpu.fragment_entry == "fs_main",
          "the WGSL entry points come from the shader manifest's `entry` map");
    check(pipeline.webgpu.source.find("@vertex") != std::string_view::npos &&
              pipeline.webgpu.source.find("fn vs_main") != std::string_view::npos &&
              pipeline.webgpu.source.find("fn fs_main") != std::string_view::npos,
          "the module is the fixture's authored WGSL");

    // The descriptor the element passes to `Device::create_pipeline`: the WebGPU backend ignores
    // the SPIR-V fields and looks the id up in its registry (ADR-049).
    const rhi::PipelineDesc desc = element::pipeline_desc(*uvquad);
    check(desc.shader_id == pipeline.shader_id,
          "the pipeline descriptor carries the resolved shader id");
    check(desc.vertex_spirv == pipeline.vertex_spirv,
          "the descriptor still carries the native SPIR-V words");

    // The table a WebGPU device starts from, filled by the generated header's
    // `register_wgsl_shaders` (the same call a Wasm host makes after wrapping its device).
    webgpu::ShaderRegistry registry;
    element_wgsl_add_on::register_wgsl_shaders(registry);
    const webgpu::WgslProgram* program = registry.find(desc.shader_id);
    check(program != nullptr, "the WebGPU table resolves the element's shader id");
    if (program != nullptr) {
        check(program->source == pipeline.webgpu.source,
              "the resolved program is the module the element resolved");
        check(program->vertex_entry == pipeline.webgpu.vertex_entry &&
                  program->fragment_entry == pipeline.webgpu.fragment_entry,
              "the resolved program's entry points match the element's");
        check(program->compute_entry.empty(), "an element program is a graphics shader");
    }

    // One `kWgslModules` entry per authored shader, and it is exactly the element's program: the
    // element reference and the add-on table are the same shader id, not two parallel tables.
    bool table_matches = false;
    for (const element_wgsl_add_on::WgslModule& module : element_wgsl_add_on::kWgslModules) {
        if (module.shader_id == desc.shader_id) {
            table_matches = module.source == pipeline.webgpu.source &&
                            module.vertex_entry == pipeline.webgpu.vertex_entry &&
                            module.fragment_entry == pipeline.webgpu.fragment_entry;
        }
    }
    check(table_matches, "the element's WGSL program is the generated kWgslModules entry");

    // A Wasm host registers the element's resolved program itself (`webgpu::register_shader` with
    // these fields), without depending on the add-on-wide helper: the element data is complete.
    webgpu::ShaderRegistry from_element;
    webgpu::WgslProgram view;
    view.source = pipeline.webgpu.source;
    view.vertex_entry = pipeline.webgpu.vertex_entry;
    view.fragment_entry = pipeline.webgpu.fragment_entry;
    check(from_element.add(pipeline.shader_id, view),
          "the element's resolved program registers under its shader id");
    const webgpu::WgslProgram* element_program = from_element.find(desc.shader_id);
    check(element_program != nullptr && program != nullptr &&
              element_program->source == program->source &&
              element_program->vertex_entry == program->vertex_entry,
          "the element-registered program is the add-on table's program");

    // An id no table entry carries resolves to nothing: WebGpuPipeline turns that into its named
    // "empty or unknown shader_id" creation error, the same rejection the compile-time
    // TESSERA_ELEMENT_SHADER_UNKNOWN diagnostic gives earlier.
    check(registry.find("acme.missing") == nullptr && registry.find("acme.othershader") == nullptr,
          "unknown and foreign ids do not resolve in the WebGPU table");

    // A Vulkan-only element carries no program (its `platforms` excludes `webgpu`), so there is
    // nothing to register; the mapping layer must not invent one from the id.
    element::ElementManifest native_only = *uvquad;
    native_only.shader_pipeline.webgpu = {};
    check(native_only.shader_pipeline.webgpu.empty(),
          "a Vulkan-only element has no WGSL module to register");

    if (failures != 0) {
        tessera::testing::err() << "add_on_element_wgsl: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "add_on_element_wgsl: ok\n";
    return 0;
}
