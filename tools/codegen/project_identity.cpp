// SPDX-License-Identifier: MIT

// Project identity and import resolution for the codegen CLI (docs/specs/project-config-v1.md,
// docs/specs/automation-ids-v1.md section 2, issue #70).

#include "package_manifest.hpp"
#include "project_identity.hpp"
#include "regenerate_catalog.hpp"
#include "tessera/appfw/permission.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/ui/style/theme_asset.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace fs = std::filesystem;
namespace lowering = tessera::compiler::lowering;

// Reads the optional `ui.limits` object: each key is an integer greater than 0 that replaces the
// compiled-in default of the front end limit it names (jsx-subset-v1.md section 15). A wrong type,
// zero, a negative value or an unknown key is an error rather than a silently ignored setting.
bool read_limits(const tessera::harness::JsonValue& config, ProjectIdentity& identity,
                 std::string& why) {
    const tessera::harness::JsonValue* ui = config.find("ui");
    const tessera::harness::JsonValue* limits = ui != nullptr ? ui->find("limits") : nullptr;
    if (limits == nullptr || limits->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue::Object* entries = limits->as_object();
    if (entries == nullptr) {
        why = "`ui.limits` must be an object";
        return false;
    }
    const struct {
        std::string_view key;
        std::size_t* target;
    } known[] = {{"maxFileBytes", &identity.limits.max_file_bytes},
                 {"maxTokens", &identity.limits.max_tokens},
                 {"maxNestingDepth", &identity.limits.max_nesting_depth},
                 {"maxDiagnostics", &identity.limits.max_diagnostics},
                 {"maxComponents", &identity.limits.max_components}};
    for (const auto& [key, value] : *entries) {
        std::size_t* target = nullptr;
        for (const auto& candidate : known) {
            if (candidate.key == key) {
                target = candidate.target;
            }
        }
        if (target == nullptr) {
            why = "`ui.limits." + std::string(key) + "` is not a front end limit";
            return false;
        }
        const std::optional<std::int64_t> number = value.as_integer();
        if (!number || *number <= 0) {
            why = "`ui.limits." + std::string(key) + "` must be an integer greater than 0";
            return false;
        }
        *target = static_cast<std::size_t>(*number);
    }
    return true;
}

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

// Reads the optional `packages` array: every entry is `{ "name": string, "root": string }` plus an
// optional `"version"` (checked later by check_package_versions), with a unique name and a
// project-relative directory (no absolute path, drive letter or `..` escape). Returns false and
// sets `why` on a malformed entry; an absent/null `packages` is valid.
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

// A project-relative POSIX path with no absolute prefix or `..` escape, normalized from
// backslashes. Sets `why` and returns false on a malformed value.
bool normalize_project_path(std::string_view raw, std::string& out, std::string& why) {
    if (raw.empty()) {
        why = "must be a non-empty project-relative path";
        return false;
    }
    std::string path(raw);
    std::replace(path.begin(), path.end(), '\\', '/');
    const bool absolute = path.front() == '/' || (path.size() > 1 && path[1] == ':');
    const bool escapes = path == ".." || path == "." || path.starts_with("../") ||
                         path.find("/../") != std::string::npos || path.ends_with("/..");
    if (absolute || escapes) {
        why = "`" + path + "` must be a project-relative path";
        return false;
    }
    out = std::move(path);
    return true;
}

// Reads the optional `assets.<key>` path (`theme`, `fontPack`): a non-empty project-relative file
// name (no absolute path, drive letter or `..` escape). Returns false and sets `why` on a malformed
// entry; an absent `assets`/`assets.<key>` is valid and leaves `out` empty.
bool read_asset_path(const tessera::harness::JsonValue& config, std::string_view key,
                     std::string& out, std::string& why) {
    const tessera::harness::JsonValue* assets = config.find("assets");
    if (assets == nullptr || assets->is_null()) {
        return true;
    }
    if (!assets->is_object()) {
        why = "`assets` must be an object";
        return false;
    }
    const tessera::harness::JsonValue* entry = assets->find(key);
    if (entry == nullptr || entry->is_null()) {
        return true;
    }
    const std::optional<std::string_view> value = entry->as_string();
    if (!value || value->empty()) {
        why = "`assets." + std::string(key) + "` must be a non-empty project-relative path";
        return false;
    }
    std::string path;
    if (!normalize_project_path(*value, path, why)) {
        why = "`assets." + std::string(key) + "` " + why;
        return false;
    }
    out = std::move(path);
    return true;
}

// Reads the optional `assets.images` array: project-relative directories or files, in document
// order. Absent leaves the list empty.
bool read_image_roots(const tessera::harness::JsonValue& config, std::vector<std::string>& out,
                      std::string& why) {
    const tessera::harness::JsonValue* assets = config.find("assets");
    if (assets == nullptr || assets->is_null() || !assets->is_object()) {
        return true;
    }
    const tessera::harness::JsonValue* images = assets->find("images");
    if (images == nullptr || images->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue::Array* list = images->as_array();
    if (list == nullptr) {
        why = "`assets.images` must be an array of project-relative paths";
        return false;
    }
    for (const tessera::harness::JsonValue& entry : *list) {
        const std::optional<std::string_view> value = entry.as_string();
        std::string path;
        if (!value || !normalize_project_path(*value, path, why)) {
            why = "`assets.images` entry " + why;
            return false;
        }
        out.push_back(std::move(path));
    }
    return true;
}

// Reads one optional `assets.<key>` non-negative integer. Absent keeps the default in `out`.
bool read_asset_limit(const tessera::harness::JsonValue& config, std::string_view key,
                      std::uint64_t& out, std::string& why) {
    const tessera::harness::JsonValue* assets = config.find("assets");
    if (assets == nullptr || assets->is_null() || !assets->is_object()) {
        return true;
    }
    const tessera::harness::JsonValue* entry = assets->find(key);
    if (entry == nullptr || entry->is_null()) {
        return true;
    }
    if (!entry->is_number()) {
        why = "`assets." + std::string(key) + "` must be a non-negative integer";
        return false;
    }
    const std::optional<std::int64_t> value = entry->as_integer();
    if (!value || *value < 0) {
        why = "`assets." + std::string(key) + "` must be a non-negative integer";
        return false;
    }
    out = static_cast<std::uint64_t>(*value);
    return true;
}

// Reads the optional `assets.themePins` object: theme id -> `MAJOR[.MINOR[.PATCH]]` string. The
// pins are matched against the asset's versions later; here only the shape is validated.
bool read_theme_pins(const tessera::harness::JsonValue& config, ProjectIdentity& identity,
                     std::string& why) {
    const tessera::harness::JsonValue* assets = config.find("assets");
    const tessera::harness::JsonValue* pins =
        assets != nullptr && assets->is_object() ? assets->find("themePins") : nullptr;
    if (pins == nullptr || pins->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue::Object* members = pins->as_object();
    if (members == nullptr) {
        why = "`assets.themePins` must be an object of theme id: version pin";
        return false;
    }
    for (const tessera::harness::JsonValue::Member& member : *members) {
        const std::optional<std::string_view> text = member.second.as_string();
        if (!text || !tessera::ui::style::is_theme_version_pin(*text)) {
            why = "`assets.themePins." + member.first +
                  "` must be MAJOR, MAJOR.MINOR or MAJOR.MINOR.PATCH";
            return false;
        }
        identity.theme_pins.push_back(ThemePinSpec{member.first, std::string(*text)});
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

void report(Outcome& outcome, bool is_error, std::string text) {
    DiagnosticRecord record;
    // A message with no structured diagnostic behind it is still an entry in the document: a page
    // that showed an empty list for a failed run would be lying about what happened.
    record.severity = is_error ? "error" : "warning";
    record.message = text;
    report(outcome, is_error, std::move(text), std::move(record));
}

void report(Outcome& outcome, bool is_error, std::string text, DiagnosticRecord record) {
    if (is_error) {
        record.severity = "error";
    }
    outcome.messages.push_back(Message{is_error, std::move(text), std::move(record)});
    if (is_error) {
        outcome.exit_code = outcome.exit_code == 0 ? 1 : outcome.exit_code;
    }
}

std::optional<std::string> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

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
    std::string dependencies_error;
    if (!read_dependencies(*parsed, identity, dependencies_error)) {
        return fail(dependencies_error);
    }
    std::string permission_error;
    if (!read_permissions(*parsed, identity, permission_error)) {
        return fail(permission_error);
    }
    std::string limits_error;
    if (!read_limits(*parsed, identity, limits_error)) {
        return fail(limits_error);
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

std::optional<std::string> import_target(std::string_view from_file, std::string_view specifier,
                                         const ProjectIdentity& identity) {
    if (specifier == "tessera" || specifier == "react") {
        return std::nullopt;
    }
    if (specifier.starts_with("./") || specifier.starts_with("../")) {
        const std::size_t slash = from_file.rfind('/');
        const std::string_view base =
            slash == std::string_view::npos ? std::string_view() : from_file.substr(0, slash);
        return lowering::join_project_path(base, specifier) + ".tsx";
    }
    for (const PackageRootSpec& package : identity.packages) {
        if (specifier == package.name) {
            return lowering::join_project_path(package.root, "index") + ".tsx";
        }
        if (specifier.size() > package.name.size() &&
            specifier.compare(0, package.name.size(), package.name) == 0 &&
            specifier[package.name.size()] == '/') {
            return lowering::join_project_path(package.root,
                                               specifier.substr(package.name.size() + 1)) +
                   ".tsx";
        }
    }
    return std::nullopt;
}

} // namespace tessera::compiler::codegen::cli::internal
