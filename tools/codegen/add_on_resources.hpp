// SPDX-License-Identifier: MIT

#pragma once

#include "add_on_load.hpp"
#include "project_identity.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/schema/manifest.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The stylesheets, assets, shaders and native sources the add-ons of `tessera.json` `packages`
// contribute (ADR-082 section 3 and slice 4, docs/specs/add-on-manifest-v1.md "Stylesheets, assets,
// shaders and native sources"). The application keeps control: every kind is merged in `packages`
// order into one registry, an id or asset name is never overridden, and a clash is a build error
// naming both packages.
namespace tessera::compiler::codegen::cli::internal {

// One add-on stylesheet compiled to the blob codegen embeds, in the order it joins the cascade.
struct AddOnStylesheet {
    std::string package;
    std::string path; // project-relative POSIX path; identifies the blob
    std::string hash; // FNV-1a of the file bytes, 16 hex digits
    std::vector<std::uint8_t> blob;
};

// One asset file: `name` is the package-root-relative path, the logical name in the embedded set.
struct AddOnAsset {
    std::string package;
    std::string name;
    std::string path; // project-relative POSIX path of the file
};

// One shader entry of an add-on's shader manifest. `dir` is the project-relative directory of that
// manifest; the entry's source paths (normalized) are relative to it.
struct AddOnWgslSource {
    std::string path; // the manifest's source name, used in diagnostics
    std::string text; // the WGSL module text, embedded in the generated header
};

struct AddOnShader {
    std::string package;
    std::string dir;
    tessera::schema::ShaderEntry entry;
    std::vector<AddOnWgslSource> wgsl; // the `sources.webgpu` files, in manifest order
};

struct AddOnResources {
    std::vector<AddOnStylesheet> stylesheets; // package order, then list order
    std::vector<AddOnAsset> assets;           // package order, then path order
    std::vector<AddOnShader> shaders;         // package order, then manifest order
};

// Reports `tessera.json:1:1: <code>: <text>`, sets exit code 1 and returns false.
bool fail_add_on(Outcome& outcome, std::string_view code, const std::string& text);

// The C++ identifier fragment the generated shader header uses for a shader id (`acme.glow` ->
// `acme_glow`): the `kShaderId_`, `kSpirv_` and `kWgsl_` symbols all share it. The shader header
// emitter and the element registry writer (which resolves an element's shader reference into
// those same symbols) must agree, so both call this one function.
[[nodiscard]] std::string add_on_shader_identifier(std::string_view id);

// The entry-point name a shader manifest declares for `stage` (`main` when its `entry` map omits
// the stage, the schema default). The shader-header emitter's `kWgslModules` table and the element
// registry writer's resolved WGSL program must agree, so both call this one function.
[[nodiscard]] std::string_view add_on_stage_entry(const tessera::schema::ShaderEntry& entry,
                                                  tessera::schema::ShaderStage stage);

// Reads, checks and merges the stylesheets, assets, shaders and native paths of every add-on. The
// first problem is reported once, with exit code 1. `app_asset_manifest` is the application's own
// `tessera_embed_assets` manifest (`name = path`), or empty to skip the application-name check: an
// add-on asset whose normalized name it lists is a TESSERA_PACKAGE_COLLISION naming the manifest.
[[nodiscard]] bool merge_add_on_resources(const ProjectIdentity& identity,
                                          std::span<const LoadedAddOn> add_ons, Outcome& outcome,
                                          AddOnResources& out,
                                          std::string_view app_asset_manifest = {});

// Adds the shader entries of one add-on (`contributes.shaders`); add_on_shaders.cpp.
[[nodiscard]] bool merge_add_on_shaders(const ProjectIdentity& identity, const LoadedAddOn& add_on,
                                        Outcome& outcome, AddOnResources& out);

// The generated files of the merged resources: `<module>_add_on_stylesheets.hpp` (the blobs, in
// cascade order) and `<module>_add_on_shaders.hpp` (the shader ids, their SPIR-V words and their
// WGSL modules), each only when the add-ons contribute that kind.
[[nodiscard]] std::vector<GeneratedFile> add_on_files(std::string_view module_name,
                                                      const AddOnResources& resources);

} // namespace tessera::compiler::codegen::cli::internal
