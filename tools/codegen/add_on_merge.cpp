// SPDX-License-Identifier: MIT

// Merging add-on services and elements into the project registries (ADR-082 slice 3); see
// add_on_merge.hpp.

#include "add_on_load.hpp"
#include "add_on_merge.hpp"
#include "tessera/compiler/services/manifest.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace services = tessera::compiler::services;
namespace fs = std::filesystem;

constexpr std::string_view kApplication = "the application";

bool fail(Outcome& outcome, std::string_view code, const std::string& text) {
    report(outcome, true, "tessera.json:1:1: " + std::string(code) + ": " + text);
    outcome.exit_code = 1;
    return false;
}

std::string provider_text(const std::string& provider) {
    return provider.empty() ? std::string(kApplication) : "package `" + provider + "`";
}

// The registries under construction, with the provider of each entry (empty: the application) so a
// collision can name both sides.
class Merge {
public:
    Merge(const ProjectIdentity& identity, Outcome& outcome, ProjectContributions& out)
        : identity_(identity),
          outcome_(outcome),
          out_(out) {}

    bool project() {
        // A `ui/services.json` symbolic link that leaves the project is refused before the reader
        // opens it (#1475).
        if (!resolve_inside_root(identity_, fs::path("ui") / "services.json")) {
            return fail(outcome_, "TESSERA_SEC_PATH_ESCAPE",
                        "`ui/services.json` resolves outside the project root");
        }
        const auto manifest = services::load_services_manifest(identity_.root);
        if (!manifest) {
            return fail(outcome_, "ui/services.json: " + manifest.error().code,
                        manifest.error().message + " (at " + manifest.error().pointer + ")");
        }
        if (manifest->has_value()) {
            out_.services.emplace();
            for (const services::ManifestService& service : (*manifest)->services) {
                service_owner_.emplace_back();
                out_.services->services.push_back(service);
            }
        }
        const std::optional<fs::path> file =
            resolve_inside_root(identity_, fs::path("ui") / "elements.json");
        if (!file) {
            return fail(outcome_, "TESSERA_SEC_PATH_ESCAPE",
                        "`ui/elements.json` resolves outside the project root");
        }
        const std::optional<std::string> text = read_file(*file);
        if (!text) {
            return true;
        }
        out_.elements_manifest = true;
        auto parsed = parse_elements_manifest(*text);
        if (!parsed) {
            return fail(outcome_, "ui/elements.json: " + parsed.error().code,
                        parsed.error().message);
        }
        element_owner_.assign(parsed->size(), std::string());
        out_.element_owner.assign(parsed->size(), std::string());
        out_.element_path.assign(parsed->size(), "ui/elements.json");
        out_.elements = std::move(*parsed);
        return true;
    }

    bool add_on(const LoadedAddOn& add_on) {
        const AddOnContributions& c = add_on.manifest.contributes;
        const std::string base = add_on.root.empty() ? std::string() : add_on.root + "/";
        if (!c.services.empty() && !add_services(add_on, base + c.services)) {
            return false;
        }
        return c.elements.empty() || add_elements(add_on, base + c.elements);
    }

private:
    bool add_services(const LoadedAddOn& add_on, const std::string& path) {
        const std::optional<fs::path> file = resolve_inside_root(identity_, fs::path(path));
        if (!file) {
            return fail(outcome_, "TESSERA_SEC_PATH_ESCAPE",
                        "`" + path + "` resolves outside the project root");
        }
        const std::optional<std::string> text = read_file(*file);
        if (!text) {
            return fail(outcome_, "TESSERA_PACKAGE_CONTRIBUTION_MISSING",
                        "`" + path + "` cannot be read");
        }
        const auto parsed = services::parse_services_manifest(*text);
        if (!parsed) {
            return fail(outcome_, path + ": " + parsed.error().code,
                        parsed.error().message + " (at " + parsed.error().pointer + ")");
        }
        if (!out_.services) {
            out_.services.emplace();
        }
        for (const services::ManifestService& service : parsed->services) {
            if (service.id.starts_with("tessera.")) {
                return fail(outcome_, "TESSERA_PACKAGE_RESERVED_ID",
                            "package `" + add_on.package + "` declares service id `" + service.id +
                                "`, but the `tessera.` namespace is reserved for the framework");
            }
            const auto& known = out_.services->services;
            const auto clash = std::ranges::find_if(known, [&](const services::ManifestService& s) {
                return s.id == service.id || s.name == service.name;
            });
            if (clash != known.end()) {
                const std::string& other =
                    service_owner_[static_cast<std::size_t>(clash - known.begin())];
                return fail(outcome_, "TESSERA_PACKAGE_COLLISION",
                            "service `" + service.name + "` (id `" + service.id +
                                "`) of package `" + add_on.package + "` collides with service `" +
                                clash->name + "` (id `" + clash->id + "`) of " +
                                provider_text(other));
            }
            service_owner_.push_back(add_on.package);
            out_.services->services.push_back(service);
        }
        return true;
    }

    bool add_elements(const LoadedAddOn& add_on, const std::string& path) {
        const std::optional<fs::path> file = resolve_inside_root(identity_, fs::path(path));
        if (!file) {
            return fail(outcome_, "TESSERA_SEC_PATH_ESCAPE",
                        "`" + path + "` resolves outside the project root");
        }
        const std::optional<std::string> text = read_file(*file);
        if (!text) {
            return fail(outcome_, "TESSERA_PACKAGE_CONTRIBUTION_MISSING",
                        "`" + path + "` cannot be read");
        }
        auto parsed = parse_elements_manifest(*text);
        if (!parsed) {
            return fail(outcome_, path + ": " + parsed.error().code, parsed.error().message);
        }
        for (ElementEntry& element : *parsed) {
            const auto clash = std::ranges::find(out_.elements, element.id, &ElementEntry::id);
            if (clash != out_.elements.end()) {
                const std::string& other =
                    element_owner_[static_cast<std::size_t>(clash - out_.elements.begin())];
                return fail(outcome_, "TESSERA_PACKAGE_COLLISION",
                            "element `" + element.id + "` of package `" + add_on.package +
                                "` collides with the element of the same id of " +
                                provider_text(other));
            }
            element_owner_.push_back(add_on.package);
            out_.element_owner.push_back(add_on.package);
            out_.element_path.push_back(path);
            out_.elements.push_back(std::move(element));
        }
        return true;
    }

    const ProjectIdentity& identity_;
    Outcome& outcome_;
    ProjectContributions& out_;
    std::vector<std::string> service_owner_;
    std::vector<std::string> element_owner_;
};

// --- Shader references of element manifests (issue #1137) --------------------------------
//
// An element names its pipeline shader in `ui/elements.json`. A bare identifier is a framework
// shader (`batched2d`, resolved by the RHI's own id constants); a reverse-DNS name (`acme.glow`)
// is an add-on shader and is resolved here, after the add-on shader tables are merged. The checks
// are compile-time diagnostics, not link errors: a typo, a cross-add-on reference, or a shader
// the native lane cannot compile stops the run with a stable code naming the element and shader.

constexpr std::string_view kElementsFile = "ui/elements.json";

bool is_add_on_shader_reference(std::string_view id) {
    return id.find('.') != std::string_view::npos;
}

// An element that names no `platforms` supports every lane (custom-elements-v1 section 3); naming
// `webgpu` explicitly does too. Only a listed set that omits it is Vulkan-only, and only then may
// a referenced shader omit `sources.webgpu` (shader-manifest-v1 section 3's note).
bool element_supports_webgpu(const ElementEntry& element) {
    return element.platforms.empty() ||
           std::ranges::any_of(element.platforms,
                               [](const std::string& platform) { return platform == "webgpu"; });
}

const AddOnShader* find_add_on_shader(const AddOnResources& resources, std::string_view id) {
    const auto found = std::ranges::find(resources.shaders, id, [](const AddOnShader& shader) {
        return std::string_view(shader.entry.name);
    });
    return found == resources.shaders.end() ? nullptr : &*found;
}

int source_index_ending_in(const std::vector<std::string>& sources, std::string_view suffix) {
    for (std::size_t index = 0; index < sources.size(); ++index) {
        if (sources[index].ends_with(suffix)) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

std::uint32_t vertex_format_size(std::string_view format) {
    if (format == "float") {
        return 4;
    }
    if (format == "float2") {
        return 8;
    }
    if (format == "float3") {
        return 12;
    }
    if (format == "float4") {
        return 16;
    }
    // `ubyte4norm` and `uint` are one 4-byte word. The schema rejects anything else, so the
    // final fallback is unreachable for a parsed entry.
    return 4;
}

bool fail_element_shader(Outcome& outcome, std::string_view path, std::string_view code,
                         const std::string& text) {
    report(outcome, true, std::string(path) + ":1:1: " + std::string(code) + ": " + text);
    outcome.exit_code = 1;
    return false;
}

// Validates every shader reference of every element and resolves the pipeline shader into the
// data the generated registry emits (`ElementEntry::shader_binding`).
bool resolve_element_shaders(Outcome& outcome, ProjectContributions& out) {
    for (std::size_t index = 0; index < out.elements.size(); ++index) {
        ElementEntry& element = out.elements[index];
        const std::string& path =
            index < out.element_path.size() ? out.element_path[index] : std::string(kElementsFile);
        const std::string& owner =
            index < out.element_owner.size() ? out.element_owner[index] : std::string();
        for (const std::string& name : element.shaders) {
            if (!is_add_on_shader_reference(name)) {
                continue;
            }
            const AddOnShader* shader = find_add_on_shader(out.resources, name);
            if (shader == nullptr) {
                return fail_element_shader(outcome, path, "TESSERA_ELEMENT_SHADER_UNKNOWN",
                                           "element `" + element.id + "` names shader `" + name +
                                               "`, which no add-on contributes");
            }
            if (!owner.empty() && shader->package != owner) {
                return fail_element_shader(
                    outcome, path, "TESSERA_ELEMENT_SHADER_OWNER",
                    "element `" + element.id + "` of package `" + owner + "` names shader `" +
                        name + "` of package `" + shader->package +
                        "`; an add-on's element may reference only its own shaders");
            }
            if (shader->entry.vulkan_sources.empty()) {
                // The schema requires `sources.vulkan` today, so this is a guard for the
                // documented Vulkan-only rule rather than a reachable state: a WGSL-only shader
                // has no SPIR-V for the native lane.
                return fail_element_shader(
                    outcome, path, "TESSERA_ELEMENT_SHADER_WGSL_ONLY",
                    "element `" + element.id + "` names shader `" + name +
                        "`, which has no Vulkan source; the native lane needs SPIR-V compiled "
                        "from GLSL");
            }
            if (element_supports_webgpu(element) && shader->entry.webgpu_sources.empty()) {
                // The WebGPU lane resolves the same reference against its WGSL table; a shader
                // without `sources.webgpu` cannot be registered there (issue #1137). An element
                // that excludes `webgpu` (a Vulkan-only element) is allowed to name one.
                return fail_element_shader(
                    outcome, path, "TESSERA_ELEMENT_SHADER_WGSL_MISSING",
                    "element `" + element.id + "` names shader `" + name +
                        "`, which has no `sources.webgpu`; the WebGPU lane needs an embedded WGSL "
                        "module (mark the element Vulkan-only with `platforms` if that is "
                        "intended)");
            }
        }
        if (!is_add_on_shader_reference(element.pipeline_shader)) {
            continue; // a framework id, or no pipeline shader (the parser requires one)
        }
        const AddOnShader* shader = find_add_on_shader(out.resources, element.pipeline_shader);
        if (shader == nullptr) {
            continue; // already reported by the loop above
        }
        ElementShaderBinding binding;
        binding.shader_id = shader->entry.name;
        binding.identifier = add_on_shader_identifier(binding.shader_id);
        binding.vertex_source = source_index_ending_in(shader->entry.vulkan_sources, ".vert");
        binding.fragment_source = source_index_ending_in(shader->entry.vulkan_sources, ".frag");
        // An element pipeline is a graphics pipeline: both stages must exist, whether or not the
        // manifest's `stages` list mentions them (a compute-only entry has neither).
        if (binding.vertex_source < 0 || binding.fragment_source < 0) {
            return fail_element_shader(
                outcome, path, "TESSERA_ELEMENT_SHADER_STAGE",
                "element `" + element.id + "` names shader `" + element.pipeline_shader +
                    "`, which has no " +
                    (binding.vertex_source < 0 ? std::string("vertex") : std::string("fragment")) +
                    " source (`.vert`/`.frag`); a custom-element pipeline needs both stages");
        }
        if (shader->entry.push_constants) {
            binding.push_constant_size = shader->entry.push_constants->size;
        }
        if (element_supports_webgpu(element)) {
            // Resolved for the WebGPU lane as well (issue #1137): the generated registry names the
            // shader header's `kWgsl_<id>` module and the manifest's entry points, so the element
            // registers the program with `webgpu::ShaderRegistry` under the same `shader_id`.
            binding.has_webgpu = !shader->wgsl.empty();
            binding.vertex_entry = std::string(
                add_on_stage_entry(shader->entry, tessera::schema::ShaderStage::Vertex));
            binding.fragment_entry = std::string(
                add_on_stage_entry(shader->entry, tessera::schema::ShaderStage::Fragment));
        }
        // Packed in ascending location order: the manifest records locations/formats/semantics
        // but no offsets or stride (docs/specs/shader-manifest-v1.md section 3), so the compiler
        // lays the attributes out sequentially. The element's vertex buffer must match.
        std::vector<const schema::VertexAttribute*> attributes;
        attributes.reserve(shader->entry.vertex_layout.size());
        for (const schema::VertexAttribute& attribute : shader->entry.vertex_layout) {
            attributes.push_back(&attribute);
        }
        std::ranges::sort(attributes, [](const schema::VertexAttribute* left,
                                         const schema::VertexAttribute* right) {
            return left->location < right->location;
        });
        std::uint32_t offset = 0;
        for (const schema::VertexAttribute* attribute : attributes) {
            binding.vertex_attributes.push_back(ResolvedVertexAttribute{
                attribute->location, offset, attribute->format, attribute->semantic});
            offset += vertex_format_size(attribute->format);
        }
        binding.vertex_stride = offset;
        element.shader_binding = std::move(binding);
    }
    return true;
}

} // namespace

bool load_project_contributions(const ProjectIdentity& identity, Outcome& outcome,
                                ProjectContributions& out, std::string_view app_asset_manifest) {
    std::vector<LoadedAddOn> add_ons;
    if (!load_add_on_manifests(identity, outcome, add_ons)) {
        return false;
    }
    Merge merge(identity, outcome, out);
    if (!merge.project()) {
        return false;
    }
    if (!std::ranges::all_of(add_ons,
                             [&](const LoadedAddOn& add_on) { return merge.add_on(add_on); })) {
        return false;
    }
    if (!merge_add_on_resources(identity, add_ons, outcome, out.resources, app_asset_manifest)) {
        return false;
    }
    // Issue #1137: an element's `pipeline.shader`/`shaders` reference resolves against the merged
    // add-on shader table now that both are known.
    return resolve_element_shaders(outcome, out);
}

} // namespace tessera::compiler::codegen::cli::internal
