// SPDX-License-Identifier: MIT

// `tessera.json` reading: the fields that build the `ProjectIdentity` of a codegen run
// (docs/specs/project-config-v1.md). Split out of `project_identity.cpp` when the package,
// dependency, permission, limit, asset and i18n readers pushed that unit past the size limit.
//
// Every field here is untrusted project input (docs/design/security.md section 2), so each reader
// validates as it copies: the namespace and locale tags are spellings the emitter can write into
// generated C++, the limits are bounded, and a malformed value fails the run with a diagnostic
// naming the field.

#include "package_manifest.hpp"
#include "project_assets.hpp"
#include "project_identity.hpp"
#include "regenerate_catalog.hpp"
#include "regenerate_config.hpp"
#include "regenerate_optimize.hpp"
#include "tessera/appfw/permission.hpp"
#include "tessera/compiler/image_capabilities.hpp"
#include "tessera/compiler/spelling.hpp"
#include "tessera/harness/json_parse.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace fs = std::filesystem;
namespace spelling = tessera::compiler::spelling;

// Reads the optional `permissions` array (docs/specs/permissions-v1.md section 7): a list of the
// permission ids of section 3, deduplicated into a mask. Returns false and sets `why` on an id
// outside the set, naming the valid ones - a typo here would otherwise become a permission the app
// cannot request and a manifest entry nobody meant.
bool read_permissions(const tessera::harness::JsonValue& config, ProjectIdentity& identity,
                      std::string& why) {
    const tessera::harness::JsonValue* permissions = config.find("permissions");
    if (permissions == nullptr || permissions->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue::Array* entries = permissions->as_array();
    if (entries == nullptr) {
        why = "`permissions` must be an array of permission ids";
        return false;
    }
    for (const tessera::harness::JsonValue& entry : *entries) {
        const std::optional<std::string_view> id = entry.as_string();
        if (!id || id->empty()) {
            why = "every `permissions` entry must be a non-empty string";
            return false;
        }
        tessera::appfw::Permission permission = tessera::appfw::Permission::Camera;
        if (!tessera::appfw::permission_from_name(*id, permission)) {
            why = "`permissions` entry `" + std::string(*id) +
                  "` is not a permission: camera, microphone, location, notifications, "
                  "photo-library, file-access";
            return false;
        }
        // A duplicate is not an error: declaring `camera` twice is the same intent, and failing a
        // build over it would be hostile. The mask makes it a no-op.
        identity.permissions |= tessera::appfw::permission_mask(permission);
    }
    return true;
}

} // namespace

// Reads the optional `packages` array: every entry is `{ "name": string, "root": string }` plus an
// optional `"version"` (checked later by check_package_versions), with a unique name and a
// project-relative directory (no absolute path, drive letter or `..` escape). Returns false and
// sets `why` on a malformed entry; an absent/null `packages` is valid. Declared in
// `project_identity.hpp` (not an anonymous-namespace helper) because the folder loader resolves
// bare specifiers through the same table.
bool read_packages(const tessera::harness::JsonValue& config, ProjectIdentity& identity,
                   std::string& why) {
    const tessera::harness::JsonValue* packages = config.find("packages");
    if (packages == nullptr || packages->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue::Array* entries = packages->as_array();
    if (entries == nullptr) {
        why = "`packages` must be an array of { \"name\", \"root\" } objects";
        return false;
    }
    for (const tessera::harness::JsonValue& entry : *entries) {
        const tessera::harness::JsonValue* name_node = entry.find("name");
        const tessera::harness::JsonValue* root_node = entry.find("root");
        const std::optional<std::string_view> name =
            name_node != nullptr ? name_node->as_string() : std::nullopt;
        const std::optional<std::string_view> root_value =
            root_node != nullptr ? root_node->as_string() : std::nullopt;
        if (!name || name->empty() || !root_value || root_value->empty()) {
            why = "every `packages` entry needs a non-empty `name` and `root`";
            return false;
        }
        if (name->find('/') != std::string_view::npos ||
            name->find('\\') != std::string_view::npos) {
            why = "package name `" + std::string(*name) + "` must not contain a path separator";
            return false;
        }
        std::string root(*root_value);
        std::replace(root.begin(), root.end(), '\\', '/');
        while (root.size() > 1 && root.back() == '/') {
            root.pop_back();
        }
        const bool absolute = root.front() == '/' || (root.size() > 1 && root[1] == ':');
        const bool escapes = root == ".." || root == "." || root.starts_with("../") ||
                             root.find("/../") != std::string::npos || root.ends_with("/..");
        if (absolute || escapes) {
            why = "package root `" + root + "` must be a project-relative directory";
            return false;
        }
        for (const PackageRootSpec& existing : identity.packages) {
            if (existing.name == *name) {
                why = "duplicate package name `" + std::string(*name) + "`";
                return false;
            }
        }
        std::string version;
        if (const tessera::harness::JsonValue* version_node = entry.find("version");
            version_node != nullptr && !version_node->is_null()) {
            const std::optional<std::string_view> text = version_node->as_string();
            if (!text || !parse_requirement(*text)) {
                why = "package `" + std::string(*name) +
                      "` `version` must be a string `X.Y.Z` or `^X.Y.Z`";
                return false;
            }
            version = std::string(*text);
        }
        identity.packages.push_back(
            PackageRootSpec{std::string(*name), std::move(root), std::move(version)});
    }
    return true;
}

namespace {

// Reads the optional `app.targets` array (docs/specs/project-config-v1.md): each entry is a target
// platform id of the build-time capability table (`windows`, `linux`). The array is required by the
// spec for a new project, but tests and hand-written configs that compile a single file omit it;
// an absent array is valid and leaves the target list empty. A wrong type, an empty list or an
// unknown platform id is an error, not a silently ignored target.
bool read_targets(const tessera::harness::JsonValue& config, ProjectIdentity& identity,
                  std::string& why) {
    const tessera::harness::JsonValue* app = config.find("app");
    if (app == nullptr || app->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue* targets = app->find("targets");
    if (targets == nullptr || targets->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue::Array* entries = targets->as_array();
    if (entries == nullptr) {
        why = "`app.targets` must be an array of target platform ids";
        return false;
    }
    if (entries->empty()) {
        why = "`app.targets` must name at least one target platform";
        return false;
    }
    for (const tessera::harness::JsonValue& entry : *entries) {
        const std::optional<std::string_view> id = entry.as_string();
        if (!id || id->empty() || !tessera::compiler::image_target_known(*id)) {
            why = "`app.targets` entry `" + (id ? std::string(*id) : std::string()) +
                  "` is not a target: windows, linux";
            return false;
        }
        identity.targets.emplace_back(*id);
    }
    return true;
}

// Reads the optional `dependencies` object (project-config-v1.md): `includeDirs` (project-relative
// directories), `linkLibraries`, `modules` (the closed set of opt-in framework modules) and
// `licenseReview` (must be true when present). Unknown keys and wrong types are errors, as for
// every closed key here; absent or null is valid.
bool read_string_list(const tessera::harness::JsonValue& object, std::string_view key,
                      std::vector<std::string>& out, std::string& why) {
    const tessera::harness::JsonValue* node = object.find(key);
    if (node == nullptr || node->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue::Array* entries = node->as_array();
    if (entries == nullptr) {
        why = "`dependencies." + std::string(key) + "` must be an array of strings";
        return false;
    }
    for (const tessera::harness::JsonValue& entry : *entries) {
        const std::optional<std::string_view> text = entry.as_string();
        if (!text || text->empty()) {
            why = "every `dependencies." + std::string(key) + "` entry must be a non-empty string";
            return false;
        }
        out.emplace_back(*text);
    }
    return true;
}

bool is_project_relative(std::string& path) {
    std::replace(path.begin(), path.end(), '\\', '/');
    const bool absolute = path.front() == '/' || (path.size() > 1 && path[1] == ':');
    const bool escapes = path == ".." || path.starts_with("../") ||
                         path.find("/../") != std::string::npos || path.ends_with("/..");
    return !absolute && !escapes;
}

bool read_dependencies(const tessera::harness::JsonValue& config, ProjectIdentity& identity,
                       std::string& why) {
    const tessera::harness::JsonValue* node = config.find("dependencies");
    if (node == nullptr || node->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue::Object* members = node->as_object();
    if (members == nullptr) {
        why = "`dependencies` must be an object";
        return false;
    }
    for (const tessera::harness::JsonValue::Member& member : *members) {
        if (member.first != "includeDirs" && member.first != "linkLibraries" &&
            member.first != "modules" && member.first != "licenseReview") {
            why = "`dependencies." + member.first + "` is not a dependencies field";
            return false;
        }
    }
    DependenciesSpec& spec = identity.dependencies;
    if (!read_string_list(*node, "includeDirs", spec.include_dirs, why) ||
        !read_string_list(*node, "linkLibraries", spec.link_libraries, why)) {
        return false;
    }
    for (std::string& dir : spec.include_dirs) {
        if (!is_project_relative(dir)) {
            why = "`dependencies.includeDirs` entry `" + dir +
                  "` must be a project-relative directory";
            return false;
        }
    }
    std::vector<std::string> modules;
    if (!read_string_list(*node, "modules", modules, why)) {
        return false;
    }
    for (std::string& module : modules) {
        if (module != "sqlite") {
            why = "`dependencies.modules` entry `" + module + "` is not a module: sqlite";
            return false;
        }
        if (std::find(spec.modules.begin(), spec.modules.end(), module) == spec.modules.end()) {
            spec.modules.push_back(std::move(module));
        }
    }
    if (const tessera::harness::JsonValue* review = node->find("licenseReview");
        review != nullptr && !review->is_null()) {
        const std::optional<bool> value = review->as_bool();
        if (!value || !*value) {
            why = "`dependencies.licenseReview` must be true (ADR-013)";
            return false;
        }
    }
    return true;
}

std::optional<fs::path> find_config(const fs::path& start) {
    for (fs::path dir = start;; dir = dir.parent_path()) {
        std::error_code error;
        if (fs::is_regular_file(dir / "tessera.json", error)) {
            return dir / "tessera.json";
        }
        if (!dir.has_parent_path() || dir.parent_path() == dir) {
            return std::nullopt;
        }
    }
}

} // namespace

std::optional<ProjectIdentity> resolve_identity(const Options& options, Outcome& outcome) {
    const fs::path first_input =
        options.base_dir.empty() ? fs::path(options.inputs.front())
                                 : fs::path(options.base_dir) / fs::path(options.inputs.front());
    const fs::path first = fs::absolute(first_input).parent_path();
    const std::optional<fs::path> config =
        find_config(options.root.empty() ? first : fs::absolute(fs::path(options.root)));
    ProjectIdentity identity;
    identity.salt = options.salt;
    if (!options.root.empty()) {
        identity.root = fs::absolute(fs::path(options.root));
    } else {
        identity.root = config ? config->parent_path() : first;
    }
    if (!identity.salt.empty() || !config) {
        // A config can still declare package roots without providing the salt, so the file is read
        // below whenever it exists.
        if (!config) {
            return identity;
        }
    }
    const auto fail = [&](const std::string& why) {
        report(outcome, true, "tessera_codegen: " + config->generic_string() + ": " + why);
        outcome.exit_code = 1;
        return std::optional<ProjectIdentity>();
    };
    const std::optional<std::string> text = read_file(*config);
    if (!text) {
        return fail("cannot read the file");
    }
    const auto parsed = tessera::harness::parse_json(*text);
    if (!parsed) {
        return fail("not valid JSON (offset " + std::to_string(parsed.error().offset) + ")");
    }
    std::string package_error;
    if (!read_packages(*parsed, identity, package_error)) {
        return fail(package_error);
    }
    std::string targets_error;
    if (!read_targets(*parsed, identity, targets_error)) {
        return fail(targets_error);
    }
    std::string dependencies_error;
    if (!read_dependencies(*parsed, identity, dependencies_error)) {
        return fail(dependencies_error);
    }
    std::string permission_error;
    if (!read_permissions(*parsed, identity, permission_error)) {
        return fail(permission_error);
    }
    std::string limits_error;
    if (!read_ui_limits(*parsed, identity, limits_error)) {
        return fail(limits_error);
    }
    std::string cost_error;
    if (!read_ui_cost(*parsed, identity, cost_error)) {
        return fail(cost_error);
    }
    std::string hooks_error;
    if (!read_ui_hooks(*parsed, identity, hooks_error)) {
        return fail(hooks_error);
    }
    std::string compiler_error;
    if (!read_compiler(*parsed, identity, compiler_error)) {
        return fail(compiler_error);
    }
    std::string config_error;
    if (!read_config_section(*parsed, identity, config_error) ||
        !read_net_section(*parsed, identity, config_error)) {
        return fail(config_error);
    }
    std::string theme_error;
    if (!read_asset_path(*parsed, "theme", identity.theme, theme_error)) {
        return fail(theme_error);
    }
    if (!read_asset_path(*parsed, "fontPack", identity.font_pack, theme_error)) {
        return fail(theme_error);
    }
    if (!read_theme_pins(*parsed, identity, theme_error)) {
        return fail(theme_error);
    }
    std::string image_error;
    if (!read_image_roots(*parsed, identity.image_roots, image_error)) {
        return fail(image_error);
    }
    std::uint64_t image_max_file = identity.image_max_file_bytes;
    if (!read_asset_limit(*parsed, "imageMaxFileBytes", image_max_file, image_error)) {
        return fail(image_error);
    }
    identity.image_max_file_bytes = image_max_file;
    std::uint64_t image_max_decoded = identity.image_max_decoded_bytes;
    if (!read_asset_limit(*parsed, "imageMaxDecodedBytes", image_max_decoded, image_error)) {
        return fail(image_error);
    }
    identity.image_max_decoded_bytes = image_max_decoded;
    std::uint64_t image_max_dimension = identity.image_max_dimension;
    if (!read_asset_limit(*parsed, "imageMaxDimension", image_max_dimension, image_error)) {
        return fail(image_error);
    }
    identity.image_max_dimension = static_cast<std::uint32_t>(image_max_dimension);
    std::string i18n_error;
    if (!read_i18n(*parsed, identity, i18n_error)) {
        return fail(i18n_error);
    }
    // `codegen.namespace` (project-config-v1.md `codegen`): the namespace of a generated header
    // that no `--namespace` flag reaches, i.e. `<module>_locales.hpp` (#1234). Optional; the
    // driver falls back to the module name when it is absent.
    if (const tessera::harness::JsonValue* codegen = parsed->find("codegen");
        codegen != nullptr && codegen->is_object()) {
        if (const tessera::harness::JsonValue* ns = codegen->find("namespace");
            ns != nullptr && !ns->is_null()) {
            const std::optional<std::string_view> value = ns->as_string();
            // The namespace is written verbatim as `namespace <name> {` in generated headers, so
            // it is `ident(::ident)*` and nothing else (#1476, docs/design/security.md section 2).
            if (!value || !spelling::is_qualified_identifier(*value)) {
                return fail("`codegen.namespace` must be a C++ namespace spelling "
                            "(`ident(::ident)*`), not a fragment or an expression");
            }
            identity.codegen_namespace = std::string(*value);
        }
    }
    if (!identity.salt.empty()) {
        return identity;
    }
    const tessera::harness::JsonValue* app = parsed->find("app");
    const tessera::harness::JsonValue* name = app != nullptr ? app->find("namespace") : nullptr;
    const std::optional<std::string_view> value =
        name != nullptr ? name->as_string() : std::nullopt;
    if (!value || value->empty()) {
        return fail(
            "`app.namespace` is required and must be a non-empty string: it is the id salt");
    }
    identity.salt = std::string(*value);
    return identity;
}

} // namespace tessera::compiler::codegen::cli::internal
