// SPDX-License-Identifier: MIT

// Merging add-on shader manifests into the shader id registry (ADR-082 slice 4, ADR-049,
// docs/specs/shader-manifest-v1.md); see add_on_resources.hpp. Nothing here compiles a shader: the
// GLSL is compiled to SPIR-V by `glslc` in the application's build (cmake/TesseraAddOns.cmake).

#include "add_on_manifest.hpp"
#include "add_on_resources.hpp"

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace fs = std::filesystem;
namespace schema = tessera::schema;

// An add-on shader id is reverse-DNS: two or more dot-separated segments of `[a-z][a-z0-9]*`. The
// framework's own ids (`batched2d`, `glass_blur`, ...) have no dot, so a collision with one is
// impossible by construction, and the `tessera.` namespace is reserved like service ids. The
// charset keeps the id a file name and, with `.` -> `_`, a unique C++ identifier.
bool valid_shader_id(std::string_view id) {
    std::size_t segments = 0;
    bool start = true;
    for (const char c : id) {
        if (c == '.') {
            if (start) {
                return false;
            }
            start = true;
        } else if (start) {
            if (c < 'a' || c > 'z') {
                return false;
            }
            ++segments;
            start = false;
        } else if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) {
            return false;
        }
    }
    return !start && segments >= 2;
}

bool glsl_extension(std::string_view path) {
    return path.ends_with(".vert") || path.ends_with(".frag") || path.ends_with(".comp");
}

// Normalizes the entry's source list in place; `vulkan` sources must be GLSL files `glslc`
// recognises by suffix. Returns false after reporting.
bool check_sources(const ProjectIdentity& identity, const fs::path& dir_on_disk,
                   const LoadedAddOn& add_on, const schema::ShaderEntry& entry,
                   std::vector<std::string>& sources, bool glsl, Outcome& outcome) {
    for (std::string& source : sources) {
        const auto normalized = normalize_package_path(source, false);
        if (!normalized || normalized->ends_with('/')) {
            return fail_add_on(outcome, "TESSERA_PACKAGE_PATH",
                               "shader `" + entry.name + "` of package `" + add_on.package +
                                   "`: source `" + source +
                                   "` is not a file path inside the package");
        }
        source = *normalized;
        std::error_code error;
        // A source spelling that resolves through a symbolic link out of the project is refused
        // before anything reads it (#1475).
        if (!inside_project_root(identity, dir_on_disk / fs::path(source))) {
            return fail_add_on(outcome, "TESSERA_SEC_PATH_ESCAPE",
                               "shader `" + entry.name + "` of package `" + add_on.package +
                                   "`: source `" + source + "` resolves outside the project root");
        }
        if (!fs::is_regular_file(dir_on_disk / fs::path(source), error)) {
            return fail_add_on(outcome, "TESSERA_PACKAGE_CONTRIBUTION_MISSING",
                               "shader `" + entry.name + "` of package `" + add_on.package +
                                   "`: source `" + source + "` does not exist");
        }
        if (glsl && !glsl_extension(source)) {
            return fail_add_on(outcome, "TESSERA_PACKAGE_SHADER_SOURCE",
                               "shader `" + entry.name + "` of package `" + add_on.package +
                                   "`: Vulkan source `" + source +
                                   "` must end in .vert, .frag or .comp (glslc picks the stage)");
        }
    }
    std::vector<std::string> names;
    for (const std::string& source : sources) {
        names.push_back(fs::path(source).filename().generic_string());
    }
    std::ranges::sort(names);
    if (std::ranges::adjacent_find(names) != names.end()) {
        return fail_add_on(outcome, "TESSERA_PACKAGE_DUPLICATE",
                           "shader `" + entry.name + "` of package `" + add_on.package +
                               "` lists two sources with the same file name");
    }
    return true;
}

} // namespace

bool merge_add_on_shaders(const ProjectIdentity& identity, const LoadedAddOn& add_on,
                          Outcome& outcome, AddOnResources& out) {
    const std::string& relative = add_on.manifest.contributes.shaders;
    if (relative.empty()) {
        return true;
    }
    const std::string path = add_on.root.empty() ? relative : add_on.root + "/" + relative;
    const std::optional<std::string> text = read_file(identity.root / fs::path(path));
    if (!text) {
        return fail_add_on(outcome, "TESSERA_PACKAGE_CONTRIBUTION_MISSING",
                           "`" + path + "` cannot be read");
    }
    auto parsed = schema::parse_manifest(*text);
    if (!parsed) {
        return fail_add_on(outcome, "TESSERA_SHADER_MANIFEST_INVALID",
                           path + ": " + std::string(schema::to_string(parsed.error().code)) +
                               " at " + parsed.error().path + ": " +
                               std::string(parsed.error().detail));
    }
    const std::string dir = fs::path(path).parent_path().generic_string();
    const fs::path dir_on_disk = identity.root / fs::path(dir);
    for (schema::ShaderEntry& entry : parsed->shaders) {
        if (!valid_shader_id(entry.name)) {
            return fail_add_on(outcome, "TESSERA_PACKAGE_SHADER_ID",
                               "shader `" + entry.name + "` of package `" + add_on.package +
                                   "` must be a reverse-DNS id: dot-separated lowercase segments "
                                   "(`acme.glow`)");
        }
        if (entry.name.starts_with("tessera.")) {
            return fail_add_on(outcome, "TESSERA_PACKAGE_RESERVED_ID",
                               "package `" + add_on.package + "` declares shader id `" +
                                   entry.name +
                                   "`, but the `tessera.` namespace is reserved for the framework");
        }
        const auto clash = std::ranges::find(out.shaders, entry.name,
                                             [](const AddOnShader& s) { return s.entry.name; });
        if (clash != out.shaders.end()) {
            return fail_add_on(outcome, "TESSERA_PACKAGE_COLLISION",
                               "shader `" + entry.name + "` of package `" + add_on.package +
                                   "` collides with the shader of the same id of package `" +
                                   clash->package + "`");
        }
        if (!check_sources(identity, dir_on_disk, add_on, entry, entry.vulkan_sources, true,
                           outcome) ||
            !check_sources(identity, dir_on_disk, add_on, entry, entry.webgpu_sources, false,
                           outcome)) {
            return false;
        }
        // The WebGPU lane needs the WGSL text inside the binary (no runtime shader files), so the
        // emitter embeds it like the SPIR-V arrays. Reading here keeps the file IO with the same
        // identity checks the other contributions use.
        std::vector<AddOnWgslSource> wgsl;
        wgsl.reserve(entry.webgpu_sources.size());
        for (const std::string& source : entry.webgpu_sources) {
            const std::optional<std::string> wgsl_text = read_file(dir_on_disk / fs::path(source));
            if (!wgsl_text) {
                return fail_add_on(outcome, "TESSERA_PACKAGE_CONTRIBUTION_MISSING",
                                   "shader `" + entry.name + "` of package `" + add_on.package +
                                       "`: WGSL source `" + source + "` cannot be read");
            }
            wgsl.push_back(AddOnWgslSource{source, *wgsl_text});
        }
        out.shaders.push_back(AddOnShader{add_on.package, dir, std::move(entry), std::move(wgsl)});
    }
    return true;
}

} // namespace tessera::compiler::codegen::cli::internal
