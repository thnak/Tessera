// SPDX-License-Identifier: MIT

#pragma once

#include "regenerate.hpp"
#include "tessera/compiler/jsx/limits.hpp"
#include "tessera/harness/json_value.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Project identity and import resolution of the codegen CLI, split out of the driver so each
// translation unit stays reviewable. The driver owns parsing, lowering and output; this unit owns
// `tessera.json` (salt, root and package roots) and the specifier -> project file mapping.
namespace tessera::compiler::codegen::cli::internal {

// One package root of the project config (docs/specs/project-config-v1.md `packages`, issue #70): a
// bare specifier resolves inside it, so a TSX component library is compiled by the same pipeline.
struct PackageRootSpec {
    std::string name;
    std::string root; // project-relative POSIX directory
    // The version the application requires (`X.Y.Z` or `^X.Y.Z`, see package_manifest.hpp); empty
    // means no check.
    std::string version;
};

struct ThemePinSpec {
    std::string theme;
    std::string pin; // MAJOR, MAJOR.MINOR or MAJOR.MINOR.PATCH
};

// `dependencies` of the project config (project-config-v1.md): what the generated CMake target
// adds. `modules` names the opt-in framework modules the app links ("sqlite" is
// `tessera_appfw_storage_sqlite`, issue #983); the build switches the matching CMake option.
struct DependenciesSpec {
    std::vector<std::string> include_dirs; // project-relative POSIX directories
    std::vector<std::string> link_libraries;
    std::vector<std::string> modules; // closed set, deduplicated, document order
};

// The documented defaults of `ui.cost` (regenerate.cpp asserts they equal `lowering::CostLimits`).
inline constexpr std::size_t kDefaultCostRecordBytes = 256;
inline constexpr std::size_t kDefaultCostRecordFields = 24;

// The project identity of one run: the id salt (empty: ids stay unassigned) and the root that
// source paths are relative to (docs/specs/automation-ids-v1.md section 2).
struct ProjectIdentity {
    std::string salt;
    std::filesystem::path root;
    // `app.targets`: the platform ids the project declares (`windows`, `linux`), in document order,
    // empty when the config omits the array. Build-time image format filtering picks the `--target`
    // row (default: the host platform) from the same table (#1299 decision 2, #1359).
    std::vector<std::string> targets;
    std::vector<PackageRootSpec> packages;
    DependenciesSpec dependencies;
    // `assets.theme` as a project-relative POSIX path, empty when the config names no theme asset.
    std::string theme;
    // `assets.themePins`: theme id -> version pin, in document order (ADR-047 item 4). Checked
    // against the theme asset's `themeVersions` when the asset is embedded.
    std::vector<ThemePinSpec> theme_pins;
    // `assets.fontPack` as project-relative POSIX paths to `font-pack.json` manifests (a string or
    // an array), empty when the app does not opt into a pack. When set, the theme asset's
    // `fontPacks` pins are checked against the manifests when the asset is embedded
    // (theme-versions-v1.md section 5).
    std::vector<std::string> font_packs;
    // `assets.images`: directories or files whose PNG/JPEG/WebP files are embedded in the generated
    // image bundle (`<module>_images.hpp`), in document order (project-config-v1.md `assets`).
    // Empty when the app references no project image; the `Image` codegen still emits the asset
    // name, and a missing asset is the sink's documented no-op.
    std::vector<std::string> image_roots;
    // `assets.imageMaxFileBytes` / `imageMaxDimension` / `imageMaxDecodedBytes`: the per-image
    // limits the bundle generator enforces at build time (docs/design/resources.md section 2.1).
    // The documented defaults; the runtime decoder enforces the same bounds.
    std::uint64_t image_max_file_bytes = 16777216;
    std::uint32_t image_max_dimension = 8192;
    std::uint64_t image_max_decoded_bytes = 67108864;
    // `ui.limits.*`: the JSX front end limits, the compiled-in defaults unless the config sets one.
    tessera::compiler::jsx::Limits limits;
    // `ui.hooks` (project-config-v1.md): the hook allowlist when the config declares one
    // (`has_hooks_allowed` is false when `ui.hooks` is absent, so an old config is unrestricted),
    // and whether a hook outside the list is an error (true) or a warning (false).
    bool has_hooks_allowed = false;
    std::vector<std::string> hooks_allowed;
    bool hooks_strict = true;
    // `ui.cost.*`: the limits of the cost warnings (compiler-diagnostics-v1.md section 3.2), the
    // compiled-in defaults unless the config sets one; 0 turns a check off.
    // Plain numbers, not `lowering::CostLimits`: this header is included by targets that do not see
    // the lowering headers. regenerate.cpp builds the limits and asserts the defaults agree.
    std::size_t cost_record_bytes = kDefaultCostRecordBytes;
    std::size_t cost_record_fields = kDefaultCostRecordFields;
    // `permissions`: the mask of the permissions this app may request (docs/specs/permissions-v1.md
    // section 7). Empty by default, so an app that declares nothing can request nothing; the
    // codegen driver turns a request for an undeclared permission into a `TESSERA_PERM_UNDECLARED`
    // diagnostic.
    std::uint64_t permissions = 0;
    // `i18n.catalogDir` (project-relative POSIX, default `locales`) and `i18n.defaultLocale`
    // (default `en-US`) of a found tessera.json; both stay empty without one. The default-locale
    // catalog is `<catalogDir>/<defaultLocale>.json` (project-config-v1.md, i18n-v1.md
    // section 8.1).
    std::string catalog_dir;
    std::string default_locale;
    // True when tessera.json has an `i18n` object. Only then does the driver emit the
    // `<module>_locales.hpp` table (issue #1234); a project that never configures i18n keeps the
    // exact output set it had before, with no empty file.
    bool has_i18n = false;
    // `i18n.locales`, as written and in document order, or `{default_locale}` when the array is
    // absent. Tags are validated (non-empty BCP-47-ish subtags, no duplicates after folding) when
    // the config is read, so the emitted table is safe C++ source.
    std::vector<std::string> locales;
    // `i18n.fallbackLocale`, defaulting to `default_locale` (project-config-v1.md `i18n`).
    std::string fallback_locale;
    // `codegen.namespace` (default `<module>::gen`), the namespace of the generated
    // `<module>_locales.hpp`; empty when the config does not name one (issue #1234).
    std::string codegen_namespace;
    // `config.allowed` and `config.values` (config-v1.md section 5), values as text in document
    // order; `<module>_config.hpp` is emitted only when the project has a `config` object.
    bool has_config = false;
    std::vector<std::string> config_allowed;
    std::vector<std::pair<std::string, std::string>> config_values;
    // `net` (project-config-v1.md `net`): `<module>_net.hpp` is emitted only when the object is
    // present. `overrides.file` is project-relative and empty when no override file is named.
    bool has_net = false;
    bool allow_cleartext = false;
    std::string overrides_file;
    bool overrides_enabled = true;
    // `net.baseUrls`: what a TSX `fetch` URL must start with.
    std::vector<std::string> fetch_base_urls;
    // `compiler.optimize` (default true) and `compiler.passes.<name>` (true for "on"), the settings
    // of the optimize stage (ADR-097, project-config-v1.md `compiler`); document order.
    bool optimize = true;
    std::vector<std::pair<std::string, bool>> passes;
};

// Appends one message; an error also makes the exit code 1 unless it was already larger. The
// three-argument form is for a message with no source diagnostic behind it (setup, usage, codegen);
// its record keeps an empty code and no span rather than inventing either
// (docs/specs/compiler-diagnostics-v1.md section 2).
void report(Outcome& outcome, bool is_error, std::string text);
void report(Outcome& outcome, bool is_error, std::string text, DiagnosticRecord record);

std::optional<std::string> read_file(const std::filesystem::path& path);

// The file on disk, inside the project root, that a project-relative path names, or null when it
// escapes the root. `target` is resolved with `fs::weakly_canonical` and refused unless it is under
// the canonical project root, so a symbolic link (file or directory) that leaves the tree is never
// followed. The same rule as the MCP project walk (`tools/mcp/src/project_files.cpp`): project
// files are untrusted input, and the codegen tools must not read outside `--root` (#1475). A file
// that does not exist is not an error here; the caller's own "cannot read" path reports that and
// this helper judges only the location.
[[nodiscard]] std::optional<std::filesystem::path>
resolve_inside_root(const ProjectIdentity& identity, const std::filesystem::path& relative);

// True when `target` (already on disk, or a project-relative spelling) resolves to a location
// inside the canonical project root.
[[nodiscard]] bool inside_project_root(const ProjectIdentity& identity,
                                       const std::filesystem::path& target);

// The optional `packages` array (`{name, root}` plus an optional version): a unique name and a
// project-relative directory, or `why` says which entry is malformed. Shared with the folder
// loader (`project_load.cpp`), which must resolve bare specifiers exactly as the driver does.
[[nodiscard]] bool read_packages(const tessera::harness::JsonValue& config,
                                 ProjectIdentity& identity, std::string& why);

// `--salt`, else `app.namespace` of the `tessera.json` at `--root` or found by walking up from the
// first input; a config that is found but has no usable namespace is an error, not a silent skip.
std::optional<ProjectIdentity> resolve_identity(const Options& options, Outcome& outcome);

// The project-relative file an import names, with the `.tsx` extension the front end reads.
// Relative specifiers resolve against the importing file, bare ones against the package roots, and
// `"tessera"`/`"react"` never name a file. Nullopt means "not a project file"; lowering reports a
// specifier that does not resolve.
// True when `path` (project-relative POSIX) lies under a declared `packages` root. Package sources
// are library code compiled into the app: `ui.hooks.allowed` governs the app's own sources, so an
// imported library component does not have to have its implementation hooks allowlisted (#1843).
[[nodiscard]] bool is_package_source(const ProjectIdentity& identity, std::string_view path);

std::optional<std::string> import_target(std::string_view from_file, std::string_view specifier,
                                         const ProjectIdentity& identity);

// The `.ts` spelling of a `.tsx` path `import_target` returned (ADR-128 helper modules).
[[nodiscard]] inline std::string ts_variant(std::string_view path) {
    return std::string(path.substr(0, path.size() - 1));
}

} // namespace tessera::compiler::codegen::cli::internal
